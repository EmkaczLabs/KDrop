//! Anonymous AirDrop wake on an already-powered BlueZ adapter.
//! Each registration uses a unique object path and explicitly unregisters
//! on cleanup so immediate re-registration never collides with BlueZ.
use std::collections::HashMap;
use std::io;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};

use owly_airdrop::proto::ble::{APPLE_COMPANY_ID, Advert, INTERVAL_MS};
use uuid::Uuid;
use zbus::zvariant::{ObjectPath, OwnedObjectPath, Value};

const MANAGER: &str = "org.bluez.LEAdvertisingManager1";
static NEXT_WAKE_ID: AtomicU64 = AtomicU64::new(0);

struct Advertisement(Advert);

#[zbus::interface(name = "org.bluez.LEAdvertisement1")]
impl Advertisement {
    fn release(&self) {}

    #[zbus(property, name = "Type")]
    fn kind(&self) -> &str {
        "peripheral"
    }

    #[zbus(property)]
    fn min_interval(&self) -> u32 {
        INTERVAL_MS
    }

    #[zbus(property)]
    fn max_interval(&self) -> u32 {
        INTERVAL_MS
    }

    #[zbus(property)]
    fn manufacturer_data(&self) -> HashMap<u16, Value<'_>> {
        HashMap::from([(APPLE_COMPANY_ID, Value::from(self.0.manufacturer_data()))])
    }
}

pub struct WakeRegistration {
    conn: zbus::Connection,
    adapter: OwnedObjectPath,
    path: OwnedObjectPath,
    unregistered: Arc<AtomicBool>,
}

impl Drop for WakeRegistration {
    fn drop(&mut self) {
        if self.unregistered.swap(true, Ordering::AcqRel) {
            return;
        }
        let conn = self.conn.clone();
        let adapter = self.adapter.clone();
        let path = self.path.clone();
        if let Ok(handle) = tokio::runtime::Handle::try_current() {
            handle.spawn(async move {
                let _ = unregister_advertisement(&conn, &adapter, &path).await;
            });
        }
    }
}

async fn unregister_advertisement(
    conn: &zbus::Connection,
    adapter: &OwnedObjectPath,
    path: &OwnedObjectPath,
) -> io::Result<()> {
    let result = conn
        .call_method(
            Some("org.bluez"),
            adapter.as_ref(),
            Some(MANAGER),
            "UnregisterAdvertisement",
            &(path.as_ref(),),
        )
        .await;
    let _ = conn.object_server().remove::<Advertisement, _>(path).await;
    result.map(|_| ()).map_err(io::Error::other)
}

fn next_object_path() -> OwnedObjectPath {
    let seq = NEXT_WAKE_ID.fetch_add(1, Ordering::Relaxed);
    let path = format!(
        "/com/github/EmkaczLabs/KDrop/wake_{}_{}",
        std::process::id(),
        seq
    );
    ObjectPath::try_from(path)
        .expect("wake object path must be valid")
        .into()
}

/// Keep this registration alive for the requesting discovery or transfer.
pub async fn register() -> io::Result<WakeRegistration> {
    let tag = Uuid::new_v4().as_bytes()[..3].try_into().unwrap();
    let path = next_object_path();
    let conn = zbus::connection::Builder::system()
        .and_then(|b| b.serve_at(path.as_ref(), Advertisement(Advert::anonymous(tag))))
        .map_err(io::Error::other)?
        .build()
        .await
        .map_err(io::Error::other)?;
    let objects = zbus::fdo::ObjectManagerProxy::builder(&conn)
        .destination("org.bluez")
        .and_then(|b| b.path("/"))
        .map_err(io::Error::other)?
        .build()
        .await
        .map_err(io::Error::other)?
        .get_managed_objects()
        .await
        .map_err(io::Error::other)?;
    for (adapter, interfaces) in objects {
        let powered = interfaces
            .iter()
            .find(|(i, _)| i.as_str() == "org.bluez.Adapter1")
            .and_then(|(_, props)| props.get("Powered"))
            .and_then(|v| v.downcast_ref::<bool>().ok())
            .unwrap_or(false);
        if !powered || !interfaces.keys().any(|i| i.as_str() == MANAGER) {
            continue;
        }
        let options: HashMap<&str, Value<'_>> = HashMap::new();
        conn.call_method(
            Some("org.bluez"),
            adapter.as_ref(),
            Some(MANAGER),
            "RegisterAdvertisement",
            &(path.as_ref(), options),
        )
        .await
        .map_err(io::Error::other)?;
        return Ok(WakeRegistration {
            conn,
            adapter,
            path,
            unregistered: Arc::new(AtomicBool::new(false)),
        });
    }
    let _ = conn.object_server().remove::<Advertisement, _>(&path).await;
    Err(io::Error::other(
        "no powered adapter supports LE advertising",
    ))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn generates_unique_valid_object_paths() {
        let first = next_object_path();
        let second = next_object_path();
        assert_ne!(first, second);
        assert!(
            first
                .as_str()
                .starts_with("/com/github/EmkaczLabs/KDrop/wake_")
        );
    }
}
