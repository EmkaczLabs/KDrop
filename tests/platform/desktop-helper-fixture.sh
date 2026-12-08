#!/bin/sh
# An isolated synthetic helper for the notification/tray integration test.
printf '%s\n' '{"event":"backend.ready","protocol_version":1}'
while IFS= read -r line; do
    case "$line" in
        *'"command":"probe"'*)
            printf '%s\n' '{"event":"session.ended","code":"release_unconfirmed","radio_owned":true}'
            printf '%s\n' '{"event":"transfer.incoming","transfer_id":"offer-a","sender":{"name":"Fixture"},"files":[{"name":"a"}]}'
            printf '%s\n' '{"event":"transfer.incoming","transfer_id":"offer-b","sender":{"name":"Fixture"},"files":[{"name":"b"}]}'
            ;;
        *'"command":"stop"'*) exit 0 ;;
    esac
done
