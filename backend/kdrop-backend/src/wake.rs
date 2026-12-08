//! Anonymous AirDrop wake on an already-powered BlueZ adapter.
//! The dedicated bus connection owns its advertisement, so cancellation or
//! process exit removes it in BlueZ without changing adapter power or peers.
use std::collections::HashMap;
use std::io;

use owly_airdrop::proto::ble::{APPLE_COMPANY_ID, Advert, INTERVAL_MS};
use uuid::Uuid;
use zbus::zvariant::{ObjectPath, Value};

const MANAGER: &str = "org.bluez.LEAdvertisingManager1";
const PATH: &str = "/com/github/EmkaczLabs/KDrop/wake";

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

/// Keep this connection alive for the requesting discovery or transfer.
pub async fn register() -> io::Result<zbus::Connection> {
    let tag = Uuid::new_v4().as_bytes()[..3].try_into().unwrap();
    let conn = zbus::connection::Builder::system()
        .and_then(|b| b.serve_at(PATH, Advertisement(Advert::anonymous(tag))))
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
    for (path, interfaces) in objects {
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
            path,
            Some(MANAGER),
            "RegisterAdvertisement",
            &(ObjectPath::try_from(PATH).unwrap(), options),
        )
        .await
        .map_err(io::Error::other)?;
        return Ok(conn);
    }
    Err(io::Error::other(
        "no powered adapter supports LE advertising",
    ))
}
