"""Compact PyTorch GRU for pre-open price drift and locked-order toxicity."""

from __future__ import annotations

import torch
import torch.nn as nn


class AuctionGRU(nn.Module):
    """Two-layer GRU with separate regression, direction, and toxicity heads."""

    def __init__(
        self,
        input_dim: int,
        hidden_size: int = 128,
        num_layers: int = 2,
        dropout: float = 0.20,
    ) -> None:
        super().__init__()
        self.input_proj = nn.Linear(input_dim, hidden_size)
        self.gru = nn.GRU(
            input_size=hidden_size,
            hidden_size=hidden_size,
            num_layers=num_layers,
            dropout=dropout if num_layers > 1 else 0.0,
            batch_first=True,
        )
        self.dropout = nn.Dropout(dropout)
        self.drift_head = nn.Linear(hidden_size, 1)
        self.direction_head = nn.Linear(hidden_size, 3)  # down (-1), unchanged (0), up (+1)
        self.toxicity_head = nn.Linear(hidden_size, 1)

    def forward(self, x: torch.Tensor) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor]:
        # x: (batch, seq_len, input_dim)
        h = torch.relu(self.input_proj(x))
        out, _ = self.gru(h)
        last = self.dropout(out[:, -1, :])
        drift = self.drift_head(last).squeeze(-1)
        direction_logits = self.direction_head(last)
        toxicity_logits = self.toxicity_head(last).squeeze(-1)
        return drift, direction_logits, toxicity_logits
