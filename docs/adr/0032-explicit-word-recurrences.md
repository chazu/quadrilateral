---
status: proposed
---

# A word plan declares unsigned arithmetic and a boundary order

Some observation laws use exact arithmetic modulo 2³². Applying decimal interval arithmetic to these equations would change the relation.
Keep the kind, dimension, interval and scale rules of ADR 0001 for physical quantities.

A `#WordPlan` selects one separate `#Word32` data instance. Each direct `#Tap` child supplies a signed site offset.
The source uses `%count` for integer parameters and unconstrained roles. The compiler rejects quantities with other kinds, unit literals and decimal operands.
The equality may use addition, subtraction and multiplication. Its two sides must isolate the next word with coefficient one or minus one.

1. Read every tap from the previous boundary, with periodic indexing.
2. Compute the current drive from the command and the site index.
3. Evaluate every output modulo 2³² before publishing the next boundary.

ADR 0016 places physical cells under phenomena. A word recurrence has its own plain data descriptor and no physical cell aliases.
The descriptor retains the resolved equality and the normalized polynomial. A session runs the recurrence on the world clock.
A direct equality evaluator can check every answer. Ordinary compilation and physical arithmetic keep their existing behavior without this declaration.

The fragment excludes arbitrary integer division, implicit constraints and casts from physical quantities.
A broader fragment would need new rules for uniqueness and types.
