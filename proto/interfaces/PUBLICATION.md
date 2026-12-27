# When may a reader publish?

A successful internal boundary and a successful application call are different publication units. An application that promises atomic results for a whole call must withhold intermediate frames or make its readers capable of compensation.

Run `make publication`. A [typed request](publication.quad) selects the current index only while a named instance is alive. The reader resolves the lifetime guard when it subscribes. A missing subject refuses subscription. It checks existence at each sample before applying demand. Ending a life retracts the last published fact, even if the base value has changed since then. Restarting the same subject creates a new insertion under the same key. Clients that distinguish incarnations would need an additional identity.

## Experiment

[The driver](publication.c) steps a stateless kernel one tick at a time. It writes the current index and a Boolean that alternates at every boundary. A world condition starts and ends an instance from that Boolean. A source law requires the index to stay below or equal to a supplied limit.

1. Snapshot a settled world at zero. Keep a separate private copy of the subscription and buffer its boundary frames.
2. Call `qw_run` to time eight with a limit from zero through seven. Each run fails on the first tick above its limit.
3. Inspect the actual clock, change log and recorded application calls. Do not deliver any private frames.
4. Restore the snapshot, discard the private subscription state, raise the limit and reread the live view.
5. Repeat the run. Apply its ordered frames to a temporary replica. Install the replica only after all frames validate.
6. Replay the successful calls on a fresh world. Check every lifecycle insertion and removal, the time, the replica and the final world hash.

All eight failed calls had a changed world hash and a clock at the failing tick. Their base logs contained the failed epoch. Their application call records contained no failed run. The host discarded 28 earlier successful boundary frames in total. The original public replicas remained at their initial revisions.

All 64 successful boundaries and their replays agreed. Each complete run had four starts and four ends. A second reader sampled only at zero and eight. Its final frame was empty. No function of those two endpoint answers can distinguish this history from a continuously inactive subject with the same visible endpoint values.

## Implication

[The world](../../src/world.c) commits bases and time before settling the next epoch. [Its log contract](../../include/quad/world.h) describes changes to bases even on a later contradiction. The successful-call log omits the failure. Replaying only that log cannot in general recover a world left after a failed call.

For boundary publication, accept each successfully settled boundary and record the consumed prefix. For call publication, isolate the tentative branch and publish only on success. If restoring the same world, require working snapshots, isolation from other readers, no irreversible external effects and a reset of dependent caches. The experiment uses one stateless kernel and a tiny private batch. It proves neither failure atomicity of the runtime nor general rollback of arbitrary kernels. A failed restore cannot authorize continued use of the tentative state.

**Decision.** Include sample granularity, lifetime, resolution, revision lineage and publication unit in the observation contract. Bind dependent work to the corresponding successful version. A transport receipt, solver fixed point or base write alone gives no such guarantee.
