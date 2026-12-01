# Three-Stage Matching & Equilibrium Discovery

1. **Equilibrium Discovery (`EquilibriumCalculator`):** Evaluates unique eligible limit prices using cumulative demand $D(P)$ and supply $S(P)$, maximizing executable volume $V(P) = \min(D(P), S(P))$, minimizing $|D(P) - S(P)|$, and breaking ties by proximity to `previous_close_ticks`.
2. **Three-Stage Matching (`ThreeStageMatcher`):**
   - Stage 1: Market–Market (FIFO vs FIFO)
   - Stage 2: Residual Market–Limit (FIFO market vs best-price FIFO limit)
   - Stage 3: Remaining Limit–Limit (highest bid $\ge P_{eq}$ vs lowest ask $\le P_{eq}$, FIFO)
3. **Unmatched Transfer (`TransferEngine`):** Preserves unmatched limit orders and converts unmatched market orders to limit orders at `equilibrium_price_ticks` (or `previous_close_ticks` if no price discovered).
