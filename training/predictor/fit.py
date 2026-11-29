# SPDX-License-Identifier: GPL-3.0-or-later
"""Training and export of one head. CPU, seeded, reproducible.

The loss is the Gaussian negative log-likelihood of the normalised settings
under (mu, sigma): the same sigma the search takes as its initial step, so a
parameter the features do not determine keeps a wide step and one they do
gets a narrow one.
"""
from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np
import torch
from torch import nn

from . import config, data, onnx_write


class Mlp(nn.Module):
    def __init__(self, n_in: int, hidden: list[int], n_out: int, floor: float):
        super().__init__()
        layers, last = [], n_in
        for h in hidden:
            layers += [nn.Linear(last, h), nn.ReLU()]
            last = h
        self.body = nn.Sequential(*layers)
        self.mu = nn.Linear(last, n_out)
        self.sigma = nn.Linear(last, n_out)
        self.floor = floor

    def forward(self, x):
        h = self.body(x)
        return torch.sigmoid(self.mu(h)), torch.clamp(-nn.functional.softplus(self.sigma(h)), min=self.floor)


def nll(mu, log_sigma, target, mask):
    z = (target - mu) / torch.exp(log_sigma)
    return ((0.5 * z * z + log_sigma) * mask).sum() / mask.sum()


def targets_for(u: np.ndarray, cols: list[int]) -> tuple[np.ndarray, np.ndarray]:
    """Settings by profile row, and the mask of rows the chain searches."""
    t = np.full((u.shape[0], len(cols)), 0.5, dtype=np.float32)
    mask = np.zeros(len(cols), dtype=np.float32)
    for i, c in enumerate(cols):
        if c >= 0:
            t[:, i] = u[:, c]
            mask[i] = 1.0
    return t, mask


def fit(cfg: dict, train_paths: list[Path], val_paths: list[Path], log=print) -> dict:
    tc = cfg["train"]
    torch.manual_seed(cfg["seed"])
    np.random.seed(cfg["seed"])
    torch.set_num_threads(int(tc.get("threads", 4)))
    torch.use_deterministic_algorithms(True)

    x, u, header = data.read_rows(train_paths)
    xv, uv, header_v = data.read_rows(val_paths)
    if (header["dims"], header["features"]) != (header_v["dims"], header_v["features"]):
        raise ValueError("training and validation rows have different columns")
    cols = data.profile_rows(cfg["profile_rows"], header["dims"])
    t, mask = targets_for(u, cols)
    tv, _ = targets_for(uv, cols)

    mean = x.mean(axis=0)
    std = x.std(axis=0)
    inv_std = np.where(std > 1e-6, 1.0 / np.maximum(std, 1e-6), 0.0).astype(np.float32)
    floor = float(tc["log_sigma_min"])
    net = Mlp(x.shape[1], list(cfg["model"]["hidden"]), len(cols), floor)
    opt = torch.optim.AdamW(net.parameters(), lr=tc["lr"], weight_decay=tc["weight_decay"])
    epochs, batch = int(tc["epochs"]), int(tc["batch"])
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, T_max=epochs)

    def norm(a):
        return torch.from_numpy((a - mean) * inv_std)

    xt, tt, xvt, tvt = norm(x), torch.from_numpy(t), norm(xv), torch.from_numpy(tv)
    mt = torch.from_numpy(mask)
    gen = torch.Generator().manual_seed(cfg["seed"])
    best, best_state, history = math.inf, None, []
    for epoch in range(1, epochs + 1):
        net.train()
        order = torch.randperm(xt.shape[0], generator=gen)
        for at in range(0, xt.shape[0], batch):
            idx = order[at:at + batch]
            mu, ls = net(xt[idx])
            loss = nll(mu, ls, tt[idx], mt)
            opt.zero_grad()
            loss.backward()
            opt.step()
        sched.step()
        net.eval()
        with torch.no_grad():
            mu, ls = net(xvt)
            val = float(nll(mu, ls, tvt, mt))
            mae = float(((mu - tvt).abs() * mt).sum() / (mt.sum() * tvt.shape[0]))
        history.append({"epoch": epoch, "val_nll": val, "val_mae": mae})
        if val < best:
            best, best_state = val, {k: v.clone() for k, v in net.state_dict().items()}
        if epoch == 1 or epoch % 10 == 0 or epoch == epochs:
            log(f"predictor: epoch {epoch} of {epochs}, validation nll {val:.4f}, mean abs error {mae:.4f}")
    net.load_state_dict(best_state)
    net.eval()
    with torch.no_grad():
        mu, ls = net(xvt)
        per_row = ((mu - tvt).abs().mean(dim=0)).tolist()
        mae = float(((mu - tvt).abs() * mt).sum() / (mt.sum() * tvt.shape[0]))
        # The error of always answering the middle of the box: what a head
        # that learned nothing scores.
        blind = float(((0.5 - tvt).abs() * mt).sum() / (mt.sum() * tvt.shape[0]))

    def wb(layer):
        return layer.weight.detach().numpy().T.copy(), layer.bias.detach().numpy().copy()

    hidden = [wb(m) for m in net.body if isinstance(m, nn.Linear)]
    weights = (mean, inv_std, hidden, wb(net.mu), wb(net.sigma), floor)
    blob = onnx_write.encode(*weights, producer="sonora-predictor")
    out = config.out_dir(cfg)
    model_path = out / f"{cfg['name']}.onnx"
    model_path.write_bytes(blob)

    # The file's arithmetic against PyTorch's, on validation rows.
    probe = xv[:256]
    ours = onnx_write.reference_forward(probe, *weights)
    with torch.no_grad():
        m, s = net(norm(probe))
    parity = float(np.abs(ours - torch.cat([m, s], dim=1).numpy()).max())

    report = {
        "name": cfg["name"], "config_sha256": config.config_sha256(cfg), "seed": cfg["seed"],
        "framework": f"torch=={torch.__version__.split('+')[0]}",
        "rows": {"train": int(x.shape[0]), "val": int(xv.shape[0])},
        "inputs": int(x.shape[1]), "outputs": 2 * len(cols),
        "profile_rows": cfg["profile_rows"], "trained_on_column": cols,
        "datasets": {"train_sha256": data.dataset_sha256(train_paths), "val_sha256": data.dataset_sha256(val_paths)},
        "metric": {"name": "val_mean_abs_error_normalised", "value": mae, "blind_guess": blind,
                   "per_row": dict(zip(cfg["profile_rows"], per_row))},
        "val_nll": best, "export_parity_max_abs": parity,
        "model": {"file": model_path.name, "sha256": config.sha256_file(model_path),
                  "size_bytes": model_path.stat().st_size,
                  "parameters": int(sum(p.numel() for p in net.parameters()))},
        "history": history,
    }
    (out / "fit.json").write_text(json.dumps(report, indent=1))
    return report
