use flate2::Compression;
use owly_airdrop::driver::staging::Staging;
use owly_airdrop::proto::archive::compress::{Compressor, Encoder};
use owly_airdrop::proto::archive::cpio::{Entry, odc_header, odc_trailer};
use owly_airdrop::proto::archive::extract::{Allowed, Error as ExtractError, Limits, RelPath};
use owly_airdrop::proto::archive::{Error as ArchiveError, Unpacked, Unpacker};

fn entry(name: &str, mode: u32, data: &[u8], nlink: u32) -> (Entry, Vec<u8>) {
    (
        Entry {
            name: name.to_owned(),
            mode,
            size: data.len() as u64,
            nlink,
            ino: 1,
            uid: 1000,
            gid: 1000,
            mtime: 0,
        },
        data.to_vec(),
    )
}

fn gzip_cpio(entries: &[(Entry, Vec<u8>)]) -> Vec<u8> {
    let mut cpio = Vec::new();
    for (entry, data) in entries {
        cpio.extend(odc_header(entry));
        cpio.extend(data);
    }
    cpio.extend(odc_trailer());

    let mut encoder = Encoder::new(Compressor::Gzip, Compression::default());
    let mut compressed = encoder.write(&cpio);
    compressed.extend(encoder.finish());
    compressed
}

fn allowed_files(names: &[&str]) -> Vec<Allowed> {
    names
        .iter()
        .map(|name| Allowed {
            path: RelPath::parse(name).unwrap(),
            is_directory: false,
        })
        .collect()
}

fn unpack(
    bytes: &[u8],
    allowed: &[Allowed],
    limits: Limits,
) -> Result<Vec<Unpacked>, ArchiveError> {
    let mut unpacker = Unpacker::new(
        Compressor::Gzip,
        {
            use owly_airdrop::proto::archive::extract::Rules;
            Rules::new(allowed.to_vec(), limits)
        },
        &limits,
        0,
    );
    let mut remaining = bytes;
    let mut steps = Vec::new();
    loop {
        let (used, step) = unpacker.next(remaining)?;
        remaining = &remaining[used..];
        if let Some(step) = step {
            let complete = step == Unpacked::Complete;
            steps.push(step);
            if complete {
                break;
            }
        } else if used == 0 {
            return Err(ArchiveError::Truncated);
        }
    }
    unpacker.finish()?;
    Ok(steps)
}

fn standard_limits() -> Limits {
    Limits {
        max_entries: 64,
        max_total: 1024,
    }
}

#[test]
fn real_gzip_cpio_fixtures_reject_traversal_absolute_and_unoffered_paths() {
    for name in ["../escape.txt", "/tmp/escape.txt", "not-offered.txt"] {
        let archive = gzip_cpio(&[entry(name, 0o100644, b"payload", 1)]);
        let result = unpack(&archive, &allowed_files(&["photo.png"]), standard_limits());
        assert!(
            matches!(result, Err(ArchiveError::Extract(_))),
            "accepted {name}"
        );
    }
}

#[test]
fn real_gzip_cpio_fixture_accepts_only_the_offered_regular_file() {
    let archive = gzip_cpio(&[entry("photo.png", 0o100644, b"image", 1)]);
    let steps = unpack(&archive, &allowed_files(&["photo.png"]), standard_limits()).unwrap();
    assert!(matches!(steps.first(), Some(Unpacked::File(path)) if path.to_string() == "photo.png"));
    assert!(steps.contains(&Unpacked::Data(b"image".to_vec())));
    assert!(steps.contains(&Unpacked::EndFile));
    assert_eq!(steps.last(), Some(&Unpacked::Complete));
}

#[test]
fn real_gzip_cpio_fixtures_reject_symlinks_hardlinks_and_expansion() {
    for (mode, nlink, name) in [(0o120777, 1, "photo.png"), (0o100644, 2, "photo.png")] {
        let archive = gzip_cpio(&[entry(name, mode, b"payload", nlink)]);
        let result = unpack(&archive, &allowed_files(&["photo.png"]), standard_limits());
        assert!(matches!(
            result,
            Err(ArchiveError::Extract(ExtractError::Unsupported(_)))
        ));
    }

    let archive = gzip_cpio(&[entry("photo.png", 0o100644, &[b'x'; 65], 1)]);
    let limits = Limits {
        max_entries: 64,
        max_total: 64,
    };
    assert!(matches!(
        unpack(&archive, &allowed_files(&["photo.png"]), limits),
        Err(ArchiveError::Extract(ExtractError::TooLarge))
    ));
}

#[test]
fn real_gzip_cpio_fixtures_enforce_entry_count_and_duplicates() {
    let archive = gzip_cpio(&[
        entry("a.txt", 0o100644, b"a", 1),
        entry("b.txt", 0o100644, b"b", 1),
    ]);
    let limits = Limits {
        max_entries: 1,
        max_total: 1024,
    };
    assert!(matches!(
        unpack(&archive, &allowed_files(&["a.txt", "b.txt"]), limits),
        Err(ArchiveError::Extract(ExtractError::TooManyEntries))
    ));

    let duplicate = gzip_cpio(&[
        entry("a.txt", 0o100644, b"a", 1),
        entry("a.txt", 0o100644, b"b", 1),
    ]);
    assert!(matches!(
        unpack(&duplicate, &allowed_files(&["a.txt"]), standard_limits()),
        Err(ArchiveError::Extract(ExtractError::Duplicate(_)))
    ));
}

#[tokio::test]
async fn staging_discards_partial_uploads_and_preserves_existing_files() {
    let destination = tempfile::tempdir().unwrap();
    let partial = Staging::new(destination.path()).await.unwrap();
    let partial_path = partial.path().to_path_buf();
    drop(partial);
    assert!(!partial_path.exists());
    assert_eq!(std::fs::read_dir(destination.path()).unwrap().count(), 0);

    std::fs::write(destination.path().join("photo.png"), b"existing").unwrap();
    let mut staging = Staging::new(destination.path()).await.unwrap();
    assert!(staging.path().starts_with(destination.path()));
    let received = RelPath::parse("photo.png").unwrap();
    staging.create_file(&received).await.unwrap();
    staging.write(b"incoming").await.unwrap();
    let completed = staging.finish().await.unwrap();

    assert_eq!(
        std::fs::read(destination.path().join("photo.png")).unwrap(),
        b"existing"
    );
    assert_eq!(completed, [destination.path().join("photo (1).png")]);
    assert_eq!(std::fs::read(&completed[0]).unwrap(), b"incoming");
    assert!(
        completed
            .iter()
            .all(|path| path.starts_with(destination.path()))
    );
}
