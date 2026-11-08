import io, re
txt = open(r'C:/Program Files/iTunes/iTunes.Resources/de.lproj/Localizable.strings', encoding='utf-16').read()
pairs = re.findall(r'"([A-Za-z0-9]+)"\s*=\s*"(.*?)";', txt, flags=re.S)
byval = {}
for key, val in pairs:
    byval.setdefault(val, []).append(key)
wanted = ('Zuletzt hinzugef\u00fcgt', 'Favoritenalbum', 'Zu Favoriten hinzugef\u00fcgt',
          'Satzname', 'Werk', 'Satznummer', 'Sendung', 'Staffel', 'K\u00e4ufe',
          'Compilation', 'Playlist', 'Markiert', 'Datenrate', 'H\u00f6chster',
          'Meistgespielt', 'Am wenigsten gespielt', 'Niedrigste')
out = io.open(r'C:\Users\Michael\Desktop\Open Code Projects\podsync\cpp\itkeys.txt',
              'w', encoding='utf-8')
for w in wanted:
    keys = byval.get(w, [])
    out.write(w + '  <=  ' + ', '.join(keys[:8]) + '\n')
    for key in keys[:1]:
        idx = [i for i, (k, v) in enumerate(pairs) if k == key and v == w][0]
        for k2, v2 in pairs[max(0, idx-2):idx+3]:
            out.write('    ' + k2 + ' = ' + v2[:72] + '\n')
out.close()
