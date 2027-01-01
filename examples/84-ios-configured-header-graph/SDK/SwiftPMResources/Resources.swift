import Foundation

public enum Resources {
    public static var directory: URL? {
        Bundle.module.resourceURL?.appendingPathComponent("Data", isDirectory: true)
    }
}
