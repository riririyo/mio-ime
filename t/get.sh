# get.sh SIDE: the installer, checked against the published SHA-256, and the protocol files
set -eu
R=$GITHUB_REPOSITORY; N='mio\.msi$'; [ "$1" = b ] && { R=$(cat t/b.txt); N='_windows_x64\.msi$'; }
gh api "repos/$R/releases/latest" > w/rel.json 2>w/e.txt || curl -fsSL -H "Authorization: Bearer $GH_TOKEN" "https://api.github.com/repos/$R/releases/latest" > w/rel.json
python - "$N" <<'P'
import json, re, sys
r = json.load(open('w/rel.json', encoding='utf-8')); print(r['tag_name'], r['name'], r['published_at'], r['target_commitish'])
print(r['body'])
a = [x for x in r['assets'] if re.search(sys.argv[1], x['name'])]
for x in r['assets']: print(x['name'], x['size'], x.get('digest'))
a = sorted(a, key=lambda x: -len(x['name']))[0]
open('w/url', 'w', newline='').write(a['browser_download_url']); open('w/tag', 'w', newline='').write(r['tag_name'])
sums = re.findall(r'\b[0-9a-f]{64}\b', next((l for l in r['body'].splitlines() if a['name'] in l and re.search('[0-9a-f]{64}', l)), ''))
open('w/sum', 'w', newline='').write('\n'.join(filter(None, [(a.get('digest') or '').removeprefix('sha256:'), *sums])))
P
curl -fsSL -o w/x.msi "$(cat w/url)"
S=$(sha256sum w/x.msi | cut -c1-64); echo "url $(cat w/url)"; echo "sha256 $S"; echo "published: $(cat w/sum)"
[ -s w/sum ]; for s in $(cat w/sum); do [ "$s" = "$S" ] || { echo MISMATCH; exit 3; }; done
curl -fsSL -o w/aj.json https://raw.githubusercontent.com/azooKey/AJIMEE-Bench/main/JWTD_v2/v1/evaluation_items.json
mkdir -p w/p/protocol w/pb
for f in candidate_window commands config engine_builder user_dictionary_storage; do curl -fsSL -o w/p/protocol/$f.proto "https://raw.githubusercontent.com/$R/$(cat w/tag)/src/protocol/$f.proto"; done
python -m grpc_tools.protoc -Iw/p --python_out=w/pb w/p/protocol/*.proto
