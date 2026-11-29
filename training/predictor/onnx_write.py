# SPDX-License-Identifier: GPL-3.0-or-later
"""The ONNX file of the predictor, written field by field.

The graph is small and fixed, so it is encoded directly as protobuf (the
layout of onnx.proto: ModelProto, GraphProto, NodeProto, TensorProto) rather
than through the `onnx` package, which the locked requirements do not have.
plugins/analyze/tests/tiny_onnx.h encodes its test graphs the same way.

    features [1, N] -> (x - mean) * inv_std -> Gemm, Relu (each hidden layer)
      -> Sigmoid(Gemm)                          P normalised parameters
      -> Max(Neg(Softplus(Gemm)), floor)        P log-sigmas, in [floor, 0)
      -> Concat                                 output [1, 2P]
"""
from __future__ import annotations

import struct

import numpy as np

OPSET = 13
IR_VERSION = 8


def _varint(v: int) -> bytes:
    out = bytearray()
    while v >= 0x80:
        out.append((v & 0x7F) | 0x80)
        v >>= 7
    out.append(v)
    return bytes(out)


def _fv(field: int, v: int) -> bytes:
    return _varint(field << 3) + _varint(v)


def _fb(field: int, b: bytes | str) -> bytes:
    if isinstance(b, str):
        b = b.encode()
    return _varint((field << 3) | 2) + _varint(len(b)) + b


def _tensor(name: str, a: np.ndarray) -> bytes:
    a = np.ascontiguousarray(a, dtype="<f4")
    t = b"".join(_fv(1, d) for d in a.shape) + _fv(2, 1) + _fb(8, name) + _fb(9, a.tobytes())
    return t


def _value_info(name: str, dims: list[int]) -> bytes:
    shape = b"".join(_fb(1, _fv(1, d)) for d in dims)
    return _fb(1, name) + _fb(2, _fb(1, _fv(1, 1) + _fb(2, shape)))


def _node(op: str, inputs: list[str], output: str, attrs: bytes = b"") -> bytes:
    return b"".join(_fb(1, i) for i in inputs) + _fb(2, output) + _fb(3, output) + _fb(4, op) + attrs


def _int_attr(name: str, v: int) -> bytes:
    # AttributeProto: name = 1, i = 3, type = 20 (INT = 2).
    return _fb(5, _fb(1, name) + _fv(3, v) + _fv(20, 2))


def encode(mean: np.ndarray, inv_std: np.ndarray, hidden: list[tuple[np.ndarray, np.ndarray]],
           head_mu: tuple[np.ndarray, np.ndarray], head_sigma: tuple[np.ndarray, np.ndarray],
           log_sigma_floor: float, producer: str) -> bytes:
    """Weights are [in, out] (Gemm's B), biases [out]."""
    n = int(mean.shape[0])
    p = int(head_mu[1].shape[0])
    inits = [_tensor("mean", mean.reshape(1, n)), _tensor("inv_std", inv_std.reshape(1, n)),
             _tensor("floor", np.full((1, 1), log_sigma_floor, dtype=np.float32))]
    nodes = [_node("Sub", ["features", "mean"], "centred"), _node("Mul", ["centred", "inv_std"], "h0")]
    last = "h0"
    for k, (w, b) in enumerate(hidden, 1):
        inits += [_tensor(f"w{k}", w), _tensor(f"b{k}", b)]
        nodes += [_node("Gemm", [last, f"w{k}", f"b{k}"], f"z{k}"), _node("Relu", [f"z{k}"], f"h{k}")]
        last = f"h{k}"
    inits += [_tensor("w_mu", head_mu[0]), _tensor("b_mu", head_mu[1]),
              _tensor("w_sigma", head_sigma[0]), _tensor("b_sigma", head_sigma[1])]
    nodes += [_node("Gemm", [last, "w_mu", "b_mu"], "mu_z"), _node("Sigmoid", ["mu_z"], "mu"),
              _node("Gemm", [last, "w_sigma", "b_sigma"], "sigma_z"), _node("Softplus", ["sigma_z"], "sigma_sp"),
              _node("Neg", ["sigma_sp"], "sigma_neg"), _node("Max", ["sigma_neg", "floor"], "log_sigma"),
              _node("Concat", ["mu", "log_sigma"], "prediction", _int_attr("axis", 1))]
    graph = (b"".join(_fb(1, x) for x in nodes) + _fb(2, "param_mlp_v1") + b"".join(_fb(5, x) for x in inits) +
             _fb(11, _value_info("features", [1, n])) + _fb(12, _value_info("prediction", [1, 2 * p])))
    return _fv(1, IR_VERSION) + _fb(2, producer) + _fb(7, graph) + _fb(8, _fv(2, OPSET))


def reference_forward(x: np.ndarray, mean, inv_std, hidden, head_mu, head_sigma, floor: float) -> np.ndarray:
    """The same arithmetic in numpy (float32), for the export's own check."""
    h = (x.astype(np.float32) - mean) * inv_std
    for w, b in hidden:
        h = np.maximum(h @ w + b, 0.0)
    z = h @ head_mu[0] + head_mu[1]
    mu = np.exp(-np.logaddexp(0.0, -z))  # the logistic, without overflow
    sp = np.logaddexp(0.0, h @ head_sigma[0] + head_sigma[1])
    return np.concatenate([mu, np.maximum(-sp, floor)], axis=-1).astype(np.float32)


def float_bytes(v: float) -> bytes:
    return struct.pack("<f", v)
