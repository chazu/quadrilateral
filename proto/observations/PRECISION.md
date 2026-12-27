# When do polynomial updates forget?

The [original pass](INFERENCE.md) missed `gated` because a single step can preserve all the old disagreement. A path can still guarantee progress. The [extended pass](infer.c) decides whether a **finite** bound exists for every accepted update depending on at most one previous site. It also derives a sufficient number of steps. That number need not be minimal.

Run `make infer LAW=gated` and `make infer LAW=alternating`. Run `make precision` for the full coefficient sweep. The normal suite samples 256 controlled cubics.

## Decision theorem

Let x' = P(x,u) for any integer polynomial on w-bit words, w ≥ 2. Arithmetic wraps modulo 2ʷ. Each step supplies any common input u. We require equal endpoints for every pair of seeds and every common word of commands after a uniform number of steps. These conditions are equivalent.

1. The update forgets at word size w.
2. The update forgets on two-bit words.
3. Every fixed drive parity sends both state parities to one parity. The graph of odd derivatives has no cycle.

To build the graph, use vertices 0 and 1. For each old parity p and drive parity q, include p to P(p,q) modulo two if the derivative with respect to x is odd there.

**Necessity.** If a drive permutes the two parities, repeat that drive. Opposite seeds remain different. If a cycle exists, start on it with two seeds differing by 2ʷ⁻¹. Follow the drive choices on the cycle. Higher powers of the difference vanish modulo 2ʷ. The odd derivative preserves exactly this difference, and both states move to the required next parity. This works for every w ≥ 2.

**Sufficiency.** After one step the seeds agree in at least one low bit. Integer polynomials cannot reduce this agreement under common inputs. If they agree on k ≥ 1 bits, an even derivative gains at least one bit. The linear term gains it directly. Terms of order two or more contain at least 2k factors of two. With only two vertices an acyclic odd graph allows at most one consecutive odd step. Thus at most 1+2(w−1) steps suffice.

A single tap at any fixed offset on a periodic ring follows one predecessor path. The scalar proof applies along it. For necessity use uniform seeds and uniform driving inputs, possible in this profile by setting the spatial coefficient to zero. A state-free update takes one step. Coupled taps, restricted commands, partial equations and other arithmetic need separate arguments. In particular, a two-bit test alone does not certify arbitrary ring dynamics.

## A sharper bound from 16 pairs

Track a lower bound on the number of equal low bits for each ordered pair of residues modulo four. Initialize it to zero for opposite parity, one for distinct residues of equal parity and two for equal residues.

Write P(x,u)−P(y,u) = (x−y)D(x,y,u). By factoring each power difference, D is a polynomial. On the diagonal it equals the derivative. Its value modulo four depends only on x,y,u modulo four. On different residues, subtract the low-bit agreement of the inputs from that of the outputs. On equal residues evaluate the derivative. Cap the gain at two. This is safe with the 32-bit evaluator because different residues agree on at most one bit.

For each common drive residue, send the old bound plus the gain to the ordered pair of new residues. Take the minimum over all ways to reach each pair. Cap at w and treat unreachable pairs as w. Induction gives an enclosure of every path. Each even derivative after the first step still gains a bit. Therefore the table reaches w by step 2w−1 whenever the theorem guarantees recovery. A failure by then proves persistence in this fragment.

The pass keeps the better of this bound and the earlier proof. It enables replay only if the cache fits. Reusing a prior result is safe for this single dependency. Its path starts no later than the requested replay start. The entire suffix from that start follows the same inputs, and the bound works for any value at its start. The proof needs no uniform gain per step.

## Results and limits

| Declared law | Previous replay bound | New bound | Updates for 129 revisions |
|---|---:|---:|---:|
| gated | unknown | 32 | 8,320 |
| evenSquare | 32 | 16 | 4,551 |
| eventual | 32 | 17 | 4,809 |
| alternating | untested | 63 | 11,543 continuous |

The existing moving reader checked all requested words and signed changes against a full evaluation of the source equation. Continuous evaluation took 11,543 site updates per law. Work counts exclude the proof, cache and delivery costs. The known minimum of six for `eventual` shows that the new bound remains conservative.

**Capacity counterexample.** The law `alternating` is 2x + u(x³+x+1). Alternate inputs 0,1 starting with zero. An input of zero doubles the difference and leaves both values even. Input one has odd derivative on even values. Starting with 0 and 1, the number of matching low bits after t steps is ceil(t/2) through step 63. The executable test checks every step. No 32-entry strategy that replays from an arbitrary seed is valid for this law. The planner reports the proof separately and advances continuously.

[The controlled family](laws.quad) uses P(x,u)=A(x)+uB(x), with independent cubics A and B. Every coefficient ranges from zero through three. All 65,536 source instances ran through the front end. An independent two-bit pair search classified 61,952 as persistent. The previous proofs reached 2,560 finite cases. The new proof added 1,024. Of the 3,584 finite cases, 768 received bounds above 32. This count says nothing about how many have true minima above 32. A separate four-bit pair search checked all 3,584 positive cases. The residue bound was tight on 3,536 and safe on all.

**Decision.** For single-tap polynomial laws, the compiler can separate proven persistence, bounded recovery within the cache and a bound beyond the cache. Keep unknown as a fourth result for other fragments. Distinguish the legal replay horizon from a decision to pay for replay.
