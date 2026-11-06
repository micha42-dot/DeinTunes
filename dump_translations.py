import json

with open('native/src/iopenpod/assets/translations.json', encoding='utf-8') as handle:
    catalog = json.load(handle)

for key in ['{v0:.0f} GB free', 'Device storage: {v0:.1f} GB free of {v1:.1f} GB',
            '{v0} GB', '{v0:.1f} GB']:
    print(repr(key), '=>', repr(catalog.get(key)))
