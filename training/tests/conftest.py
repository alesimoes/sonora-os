# SPDX-License-Identifier: GPL-3.0-or-later
import torch

# The tests are tiny; a few threads keep them from filling a shared machine.
torch.set_num_threads(2)
