import miniz
let input = Array("SwiftPM miniz".utf8)
var compressed = [UInt8](repeating: 0, count: Int(mz_compressBound(UInt(input.count))))
var compressedSize = UInt(compressed.count)
precondition(Int(mz_compress(&compressed, &compressedSize, input, UInt(input.count))) == Int(MZ_OK))
var output = [UInt8](repeating: 0, count: input.count)
var outputSize = UInt(output.count)
precondition(Int(mz_uncompress(&output, &outputSize, compressed, compressedSize)) == Int(MZ_OK))
precondition(outputSize == input.count && output == input)
