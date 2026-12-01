"""Optional causal Temporal Convolutional Network (TCN) for comparison."""

from __future__ import annotations

import torch
import torch.nn as nn


class CausalConv1d(nn.Module):
    """1D convolution with causal left-padding."""

    def __init__(self, in_ch: int, out_ch: int, kernel_size: int, dilation: int = 1) -> None:
        super().__init__()
        self.pad = (kernel_size - 1) * dilation
        self.conv = nn.Conv1d(in_ch, out_ch, kernel_size, padding=self.pad, dilation=dilation)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        out = self.conv(x)
        return out[:, :, : -self.pad] if self.pad > 0 else out


class AuctionTCN(nn.Module):
    """Causal TCN with drift, direction, and toxicity heads."""

    def __init__(self, input_dim: int, channels: int = 64, kernel_size: int = 3) -> None:
        super().__init__()
        self.net = nn.Sequential(
            CausalConv1d(input_dim, channels, kernel_size, dilation=1),
            nn.ReLU(),
            CausalConv1d(channels, channels, kernel_size, dilation=2),
            nn.ReLU(),
        )
        self.drift_head = nn.Linear(channels, 1)
        self.direction_head = nn.Linear(channels, 3)
        self.toxicity_head = nn.Linear(channels, 1)

    def forward(self, x: torch.Tensor) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor]:
        # x: (batch, seq_len, input_dim) -> (batch, input_dim, seq_len)
        h = self.net(x.transpose(1, 2))[:, :, -1]
        return (
            self.drift_head(h).squeeze(-1),
            self.direction_head(h),
            self.toxicity_head(h).squeeze(-1),
        )
