import Foundation
import Top
import TopResources

let value = top_value()
precondition(value == 64)
guard let directory = TopResources.Resources.directory else { fatalError("No resource directory") }
for path in ["assets/presets/default.txt", "configured/settings.txt"] {
    let data = try String(contentsOf: directory.appendingPathComponent(path), encoding: .utf8)
    precondition(Int(data.trimmingCharacters(in: .whitespacesAndNewlines)) == 64)
}
print("ok")
