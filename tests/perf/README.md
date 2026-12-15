# Emerald Performance Benchmarks

Development-only benchmark suite for release-to-release performance tracking.
It uses only Qt and the existing Emerald code.

Build:

```bash
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release -DEMERALD_BUILD_PERF_TESTS=ON
cmake --build build-perf -j
```

Run:

```bash
QT_QPA_PLATFORM=offscreen ./build-perf/emerald_perf_tests --json perf-1.5.1.json
```

Check the current run against the CI absolute budgets:

```bash
python3 tests/perf/check_perf_budget.py perf-1.5.1.json
```

Compare a new release against an older baseline:

```bash
python3 tests/perf/check_perf_budget.py perf-1.5.1.json \
  --baseline perf-1.5.0.json
```

Useful knobs:

```bash
QT_QPA_PLATFORM=offscreen ./build-perf/emerald_perf_tests \
  --notes 10000 \
  --words 250 \
  --profile heavy \
  --queries 200 \
  --json perf-large.json
```

## Window benchmark

Run the window benchmark separately from the index microbenchmarks. It opens
a disposable vault in a real window with isolated settings. The optional
number controls the note count. Use a Release build and the same Qt platform
for comparisons.

```bash
cmake -S . -B build-ui -DCMAKE_BUILD_TYPE=Release -DEMERALD_BUILD_EDITOR_TESTS=ON
cmake --build build-ui --target emerald_main_window_graph_tests -j
QT_QPA_PLATFORM=offscreen ./build-ui/emerald_main_window_graph_tests --benchmark-window 2500
```

The startup measurement ends when a sentinel search finds the last note.
Search latency includes input debounce and ends at the first results paint
event. Selection includes loading the preview. The benchmark counts sidebar
resets across four saves and measures median typing time over 15 insertions
at each end of a 10,000-line note. These diagnostics have no CI time limit.

## Vault profiles

- `classic`: the original benchmark vault shape and the default used by CI;
  Markdown notes with links, occasional math/code blocks, task/list markup, and
  shallow nested folders.
- `light`: mostly plain Markdown notes, shallow folders, a small amount of
  linking and task/list markup.
- `mixed`: frontmatter, tags, aliases, nested folders, links, math, code blocks,
  task/list markup, and local attachment image references.
- `heavy`: the mixed profile plus deeper folders, more links, more unique
  tokens, longer notes, more math/code/tables, and more generated local image
  attachments.

Metrics:

- `generate_vault`: deterministic synthetic vault creation time.
- `vault_scan`: filesystem scan and note/folder listing time.
- `search_rebuild`: full index build time.
- `startup_index_first_chunk`, `startup_index_complete`, `startup_index_chunks`
  measure a synthetic batched indexing pass. It runs after the main memory
  measurements with the first index released. The separate window benchmark
  measures startup with the application's background worker.
- `search_p50` / `search_p95`: repeated search latency.
- `search_update_note`: incremental reindex time for one edited note.
- `graph_index_rebuild`: full semantic wiki-link graph index construction.
- `graph_snapshot`: compact resolved node/edge snapshot construction.
- `graph_update_note`: incremental graph reindex time for one edited note.
- `graph_initial_layout`: background force layout through its settled result.
- `graph_render_viewport`: one stationary culled graph-canvas paint.
- `rss_graph_index_delta`, `rss_after_graph_current`: memory added by the graph
  index and retained after laying out/rendering the graph.
- `editor_set_plain_text`: load a large note into the editor.
- `editor_render_viewport`: render the editor viewport once.
- `editor_build_read_document`: parse the same large Markdown note into the
  separate presentation-only Read Mode document and install it in the editor.
- `editor_render_read_viewport`: render one viewport of the separate Read Mode
  document, including any native math, code, task, rule, and image objects.
- `editor_switch_read_note`: replace the source and presentation documents while
  Read Mode stays active.
- `editor_switch_read_wiki_dense_note`: the same replacement with 2,000 rendered
  wiki links, guarding the link-navigation path against live-layout regressions.
- `math_measure_and_paint`: repeated formula measure/paint loop.
- `rss_start_current`: resident memory after the benchmark creates `QApplication`.
- `rss_after_rebuild` / `rss_final`: observed peak RSS, using the higher value
  of the platform peak and the benchmark's own current-RSS snapshots.
- `rss_after_scan_current`, `rss_after_rebuild_current`,
  `rss_after_search_current`, `rss_after_editor_current`: current resident memory snapshots after each
  major phase, where the platform exposes it.
- `rss_search_rebuild_delta`: current resident memory added by full search
  indexing, measured from just before to just after `search_rebuild`.

For consistent release comparisons, run on the same machine, same Qt version,
same build type, and close unrelated heavy processes. Use Release builds.
CI uses the `classic` profile in `perf-budget.json`: 2500 notes, 220 words per
note, and 80 query repetitions.
