# Streaming

Generates content on worker threads and releases it again, within one memory budget. `scheduler.h` documents the
interface; this file records the decisions behind it.

## Who decides what

| Decision | Owner |
|---|---|
| What is wanted, how important it is, and what is drawn | The layer's owner; for terrain, the LOD selector |
| When it is generated, cancelled, cached and evicted | `Scheduler` |
| How it is generated | The layer's `build` function, on workers |
| Which thread runs it | `JobSystem`, through `JobSystemExecutor` |

All scheduler state belongs to one thread. Workers only run `build` and append to a locked completion queue.

## Rules

- **Order.** Only a few jobs are handed to workers at a time. Everything else is ranked again on every update, so new
  work follows the camera. `priorityBias` ranks layers against each other. `missingBoost` puts content with nothing to
  show ahead of rebuilds.
- **Versions.** A result is accepted only if its job is still the current one for that item. Raising a version, or
  changing the cosmetic density of a cosmetic layer, cancels the running job and makes its result stale.
- **Old content stays.** `find` keeps returning the previous version, with `upToDate == false`, until the new one is
  accepted.
- **Memory.** Requests that are in use, and gameplay layers, always get memory. The rest is admitted in strict priority
  order until the budget is full, looking only at the requests and never at what is loaded. Unwanted content stays
  cached until its memory is needed or `cacheUpdates` have passed.
- **Quality.** Only `LayerRole::Cosmetic` layers see the cosmetic density, so gameplay content cannot depend on it.
- **Determinism.** Once idle, the wanted content that is loaded depends only on the last requests and not on the order
  in which jobs finished. This needs `build` to depend only on its input, `Request::bytes` to be a true upper bound,
  and no failing builds. `SchedulerStats::estimateOverruns` counts violations of the second.

## Limits

- The budget can be exceeded in two cases: when required content alone is larger than it, and by one job at a time when
  outdated content holds the memory that its own replacement needs (`budgetOvercommits`).
- Two items whose priorities keep swapping at the edge of the budget are evicted and rebuilt each time. Owners should
  keep priorities steady while the camera is still.
- Only CPU results are tracked. GPU uploads and their release will be added on top of the engine's GPU layer.

## From the simple-drive- audit

Kept: missing content first, near scenery before far, old geometry until its replacement is ready, separate scenery
ranges with separate load and unload distances (`HysteresisBand`). Fixed: rebuilds that marked themselves current with
old data, a scan of every chunk for each job, and scenery whose content depended on graphics quality. Dropped: the
time-sliced generation on the main thread, because generation now runs on workers.
