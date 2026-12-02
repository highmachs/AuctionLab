# Exchange Rules & Versioning (`specifications/rules/`)

AuctionLab models NSE Pre-Open Call Auction rules as versioned YAML specifications validated at load time by `load_ruleset_yaml()` (`cpp/src/core/config.cpp`) and `specifications/schemas/ruleset.schema.json`.

## Supported Rulesets
1. `nse_equity_preopen` (`specifications/rules/nse_equity_preopen_v1.yaml`, v1.0.0)
   - Segment: `EQUITY`
   - Schedule (Asia/Kolkata):
     - Phase 1 (`09:00:00`–`09:05:00`): Market and Limit order submission, modification, and cancellation allowed.
     - Phase 2 (`09:05:00`–random closure in `[09:08:00, 09:10:00]`): Market orders are locked (`LOCKED`); only Limit order submission, modification, and cancellation are allowed.
     - Random Closure (`09:08:00`–`09:10:00`): Seeded deterministic closure timestamp; all order entry, modification, and cancellation rejected afterward.
     - Matching (`-> 09:12:00`) and Buffer (`-> 09:15:00`): Independent equilibrium discovery, three-stage matching, and unmatched order transfer to continuous trading.
2. `nse_equity_derivatives_preopen` (`specifications/rules/nse_equity_derivatives_preopen_v1.yaml`, v1.0.0)
   - Segment: `EQUITY_DERIVATIVES` (`INDEX_FUTURE`, `STOCK_FUTURE`).
   - Enforces segment/instrument-type compatibility and pre-open eligibility checks.

## Priority & Fallback Rules
- Quantity reduction at an unchanged limit price retains FIFO time priority (`qty_reduction_retains_priority: true`).
- Price changes or quantity increases lose FIFO priority and re-enter at the back of the queue.
- If no equilibrium price is discovered, unmatched market orders convert to limit orders at `previous_close_ticks` (`fallback_to_previous_close_on_no_discovery: true`).
