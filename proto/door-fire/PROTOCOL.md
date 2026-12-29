# Door and fire comparison

The game consumer needs a warning at least four simulated seconds before the doorway reaches 320 K. A warning in a run that never reaches 320 K also fails. The consumer issues its warning at the first sample of at least 314 K. Score all arms against the always-fine reference crossing for that layout, even when a cheaper arm predicts no crossing. Sample every second through minute 20. These thresholds apply to the game only.

One of four equal cells starts at 312 K. The other three start at 288 K. The two layouts swap the hot cell between the doorway and the opposite end. Both start with the same total energy and average temperature. Keep diffusion at zero to isolate information loss. Opening the door at minute 12 admits a fixed 20-second ventilation pulse. It delivers 2,500 W to the active doorway port. Each fine cell has a capacity of 2,500 J/K. The coarse cell has a capacity of 10,000 J/K. The closed-door control receives no pulse.

Compare these policies on the same model and inputs:

1. Keep full detail for the whole run.
2. Keep the room coarse while unattended. Refine at door opening and stay fine for the pulse. Use the existing mean-preserving map with zero spread.
3. Evaluate the warning requirement before discarding detail. Consider both placements of the hot cell and the maximum permitted pulse. If the placements disagree on whether the threshold can be reached, retain detail through the possible pulse. Release it when the event window closes. Also test a second consumer with thresholds of 344 K for warning and 350 K for crossing. In a run that requires both consumers, satisfy both promises.

A host-side policy may drive existing model switches. Record that boundary. Inspect whether a second consumer needs an edit to the fire. Distinguish a correct coarse prediction from a warning delivered on time. Count actual calls to the fine diffusion kernel and report the sampling cadence, which can affect that count. The zero-diffusion kernel is a work counter for this fixture. Runtime speed and real combustion are outside this comparison.

After scoring, investigate whether one retained fact lets a coarse model answer the same query. Keep exploratory outcomes separate from the comparison above.

After the initial comparison, repeat the matrix at 10 W/K of internal conductance. Use the same input, reconstruction formula, thresholds and scoring. This exploratory check asks whether an initial location remains sufficient when heat can move during the first 12 minutes.
