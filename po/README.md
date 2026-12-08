# KDrop translations

`kdrop.pot` contains messages extracted from `qml/Main.qml`, `src/main.cpp`,
`src/backend.cpp`, `src/backend/`, and `src/platform/`. English source text is
the runtime fallback; `en.po` is an optional identity catalog. `pl.po` contains
the Polish translations, including Polish three-form plural translations.

To refresh the source catalog from the repository root:

```sh
lupdate6 qml/Main.qml src/main.cpp src/backend.cpp src/backend src/platform \
  -locations absolute -ts po/kdrop_extract.ts
lconvert6 -i po/kdrop_extract.ts -o po/kdrop.pot
msgmerge --update po/pl.po po/kdrop.pot
```

Keep the `X-Qt-Contexts: true` header and the `msgctxt "Context|"` form in PO
files. Qt's `lconvert` uses that header and trailing pipe to restore each
message's Qt context in the TS file. Without the header, it treats the context
as a disambiguation comment and emits an empty TS context.

To compile the Polish catalog:

```sh
lconvert6 -target-language pl_PL -i po/pl.po -o /tmp/kdrop_pl.ts
lrelease6 /tmp/kdrop_pl.ts -qm /tmp/kdrop_pl.qm
```

Pass `-target-language pl_PL` to retain the three Polish plural forms.
