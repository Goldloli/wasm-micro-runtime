(module
  ;; One page, growable to the largest memory32. Growing it to the maximum
  ;; asks the embedder allocator for 4 GiB in one realloc_func call when
  ;; WASM_MEM_ALLOC_WITH_USAGE is on.  The memory.grow opcode also tells the
  ;; loader this memory can grow, so it is not shrunk to a single big page.
  (memory 1 65536)
  (func (export "grow") (drop (memory.grow (i32.const 65535))))
)
