import libdeflate_static

let input = Array("libdeflate round trip: abc abc abc abc abc".utf8)
guard let compressor = libdeflate_alloc_compressor(6),
      let decompressor = libdeflate_alloc_decompressor() else {
    fatalError("allocation failed")
}
defer {
    libdeflate_free_compressor(compressor)
    libdeflate_free_decompressor(decompressor)
}
var compressed = [UInt8](repeating: 0, count: 256)
let size = libdeflate_deflate_compress(compressor, input, input.count, &compressed, compressed.count)
precondition(size > 0)
var decoded = [UInt8](repeating: 0, count: input.count)
var actual = 0
let result = libdeflate_deflate_decompress(decompressor, compressed, size, &decoded, decoded.count, &actual)
precondition(result == LIBDEFLATE_SUCCESS && actual == input.count && decoded == input)
