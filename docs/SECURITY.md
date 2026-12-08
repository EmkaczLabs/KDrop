# Security notes

KDrop is not yet a functional receiver. Future incoming transfers must require explicit user approval, save only beneath a configured destination, reject path traversal and unsafe symlink behavior, and never open received files or URLs automatically. Backend arguments must be passed as argument vectors, not shell strings. Untrusted peer metadata and filenames must be treated as data. See the repository Security Policy.
