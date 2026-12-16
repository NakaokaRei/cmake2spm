import Foundation
import RuntimeData
import RuntimeDataResources

guard let directory = RuntimeDataResources.Resources.directory else {
    fatalError("Missing resource directory")
}
let preset = directory.appendingPathComponent("data/presets/default.txt")
let value = preset.path.withCString { runtime_data_read_preset($0) }
precondition(value == 42)
print(value)
