import Foundation
import WrapperResources

guard let directory = Resources.directory else {
    fatalError("Missing runtime resources")
}
let settings = try String(contentsOf: directory
    .appendingPathComponent("configured").appendingPathComponent("settings.txt"), encoding: .utf8)
let model = try String(contentsOf: directory
    .appendingPathComponent("assets").appendingPathComponent("models")
    .appendingPathComponent("model.xml"), encoding: .utf8)
precondition(settings == "42\n")
precondition(model == "<model version=\"42\"/>\n")
