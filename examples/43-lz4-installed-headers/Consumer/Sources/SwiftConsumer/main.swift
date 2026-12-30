import lz4_static

let input: [CChar] = [1, 2, 3, 4]
var compressed = [CChar](repeating: 0, count: Int(LZ4_compressBound(4)))
let capacity = Int32(compressed.count)
let count = LZ4_compress_default(input, &compressed, 4, capacity)
precondition(count > 0)
var output = [CChar](repeating: 0, count: 4)
precondition(LZ4_decompress_safe(compressed, &output, count, 4) == 4 && output == input)
