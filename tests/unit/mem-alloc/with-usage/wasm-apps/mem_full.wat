(module
  ;; The largest memory32: 65536 pages = 4 GiB, obtained from the embedder
  ;; allocator in one malloc_func call when WASM_MEM_ALLOC_WITH_USAGE is on.
  (memory 65536))
