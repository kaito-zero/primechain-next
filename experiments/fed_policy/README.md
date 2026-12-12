# Long-run Fed policy model (exploratory, 2026-12-12)

`model.py`: a toy economy in monthly steps over 200 years: the chain's issuance rules (alpha per
main prime, rings under rule A4 with backlog and the R11 split, the 5% Fed tax and validator salaries)
against an economy given by M·V = P·Y, with real output Y growing x50 over 30 years and then 2% a year.
The Fed sees prices only through noisy FX prices, votes quarterly, with a quarter's notice and at most
a 25% step for alpha. Python, no dependencies; `python3 model.py` (under a second). Output: `results.txt`.

Every number in the economy is an assumption. The model shows how the levers behave, not a forecast.

## Policies compared

| Policy | alpha (main reward) | kappa (new rings a year) | Fed tax on |
|---|---|---|---|
| fixed | 1 P, never voted | 10 | main reward |
| alpha | steers inflation | 10 | main reward |
| split | keeps main-chain mining at ~1.5x its cost | steers inflation (new rings in proportion to open rings, only while inflation is below target) | main reward |
| split+ | as split | as split | all issuance, rings too |

Scenarios: base; a 15% recession in year 60; velocity falling 30% over 5 years from year 100; the
chain made 10x faster at once in year 20 (speed) or in 5 yearly steps (speed-steps); all combined.

## Findings (base scenario, years 6-200; target 2% inflation)

| Policy | inflation mean / sd | worst year | miners' income, lowest | years the chain ran slow | years validators unpaid |
|---|---|---|---|---|---|
| fixed | 0.6% / 2.0% | +6.7% | 0.51x cost | 72 | 195 |
| alpha | 1.3% / 0.9% | -5.3% | 0.11x cost | 94 | 123 |
| split | 1.0% / 2.3% | -10.6% | 0.96x cost | 0.1 | 141 |
| split+ | 1.0% / 2.3% | -10.6% | 0.96x cost | 0.1 | 0 |

1. **Rings become the money supply.** Under every policy, rings make 80-100% of new money in the long
   run; the main chain becomes mostly the clock.
2. **alpha is the wrong lever for inflation once rings dominate.** Cutting alpha to fight ring-driven
   inflation starves main-chain miners (0.1x their cost, the chain slow for ~95 years), though prices are
   the most stable.
3. **One lever per goal works:** alpha keeps miners paid (goal 1), kappa steers inflation (goal 3), the
   Fed tax pays validators (goal 2). Miners are never below cost; inflation averages ~1% with a
   standard deviation of ~2.3%. It is looser than steering by alpha, because ring money cannot be
   withdrawn: the Fed can only slow the opening of new rings.
4. **Tax all issuance, not only the main reward.** Taxing only the main reward leaves the Fed fund
   unable to pay validators for most of 200 years, because the tax base shrinks to a few per cent of
   new money.
5. **The chain's pace is a monetary decision.** A 10x speed-up adds ~50% inflation in one year under
   every policy (~30% if phased over 5 years): ring issuance follows the main chain's pace, each ring's
   v is fixed, and alpha cannot fall below miners' cost.
6. **Holders' yield** from ring income settles at about 1.2-1.6% a year.

Robust to the random seed (5 seeds) and to noisier FX prices (5% instead of 2%).

## Not modelled

Ring mining costs and income, bank credit and the discount window, outside prices of mining costs,
people's expectations, and any adoption path other than the one above.
