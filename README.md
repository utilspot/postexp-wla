# Postal Explorer

A TypeScript + React web UI that exercises **every libpostal feature** —
_expansion_, _parsing_, _language classification_, _tokenization_,
_normalization_ and _deduplication_ — over a single JSON endpoint,
`POST /api/postal`, where a `method` field selects the operation.

The server here is a **zero-dependency emulation** that returns hardcoded JSON.
An admin page lets you switch which JSON it returns.

![Postal Explorer — the Expand tool](docs/screenshot.png)

```
postexp-wla/
├── src/            client source (TypeScript + React)
├── public/         static assets copied verbatim into dist/ (favicon.svg)
├── docs/           README assets (screenshot.png)
├── index.html      Vite entry HTML
├── dist/           BUILD OUTPUT — client files only: index.html, app.js, app.css, favicon.svg
├── server/         emulation server (plain JS, Node built-ins only)
│   ├── server.js
│   ├── admin.html  preset picker UI — part of the server
│   ├── presets.json
│   └── state.json  which preset/custom JSON is active (mutated by admin)
├── vite.config.ts
├── tsconfig*.json
└── package.json    all deps in devDependencies
```

## Install

```bash
npm install
```

Every dependency is a **devDependency** — React/ReactDOM are bundled into the
static client at build time, and the server needs nothing.

## Develop (two terminals)

```bash
npm run server   # emulation API + admin on http://localhost:3001
npm run dev      # Vite UI on http://localhost:5173 (proxies /api → :3001)
```

Open <http://localhost:5173> — this is the user-facing service (address input,
results, options). It has **no link to the admin page**.

The admin page is a **server-operator tool**, reached directly at
<http://localhost:3001/admin.html>, and only configures what the emulation
server returns.

## Build + run as one server

```bash
npm run start        # = npm run build && npm run server
```

`npm run build` emits **only client files** into `dist/`:

| file            | source                                  |
| --------------- | --------------------------------------- |
| `index.html`    | `index.html` (processed by Vite)        |
| `app.js`        | bundled `src/**` + React                |
| `app.css`       | bundled `src/styles.css`                |
| `favicon.svg`   | `public/favicon.svg` (copied verbatim)  |

Then `npm run server` serves that `dist/` at <http://localhost:3001/> and the
JSON API from the same origin.

## JSON API

There is a single endpoint, `POST /api/postal`. The `method` field in the JSON
body selects the libpostal operation; the rest of the body is that operation's
input. Known methods: `expand`, `expand_root`, `parse`, `classify_language`,
`place_languages`, `tokenize`, `normalize_string`, `normalized_tokens`,
`near_dupe_hashes`, `duplicate`, `toponym_duplicate`, `fuzzy_duplicate`
(request/response shapes are in `src/types.ts`). An unknown or missing
`method` yields `400` with an `error` message.

### `method: "expand"` / `"expand_root"`

`expand_root` uses the same request and response, but only expands the root
(name/street) part of the address.

```jsonc
// request
{
  "method": "expand",
  "address": "123 Main St NW, Springfield, IL 62704",
  "languages": ["en"],
  "address_components": ["any"],
  "options": { "lowercase": true, "transliterate": true, "...": true }
}
// response
{ "expansions": ["123 main street northwest springfield illinois 62704", "..."] }
```

### `method: "parse"`

```jsonc
// request
{ "method": "parse", "address": "781 Franklin Ave, Brooklyn, NY 11238", "language": "en", "country": "us" }
// response
{ "components": [ { "label": "house_number", "value": "781" }, { "label": "road", "value": "franklin ave" } ] }
```

### `method: "classify_language"`

```jsonc
// request
{ "method": "classify_language", "address": "781 Franklin Ave, Brooklyn, NY" }
// response
{ "languages": [ { "language": "en", "probability": 0.9821 }, { "language": "de", "probability": 0.0102 } ] }
```

### `method: "place_languages"`

Takes the `components` array a `parse` call returned.

```jsonc
// request
{ "method": "place_languages", "components": [ { "label": "house_number", "value": "781" }, { "label": "road", "value": "franklin ave" } ] }
// response
{ "languages": ["en"] }
```

### `method: "tokenize"`

`whitespace: true` splits on whitespace only instead of running the full scanner.

```jsonc
// request
{ "method": "tokenize", "address": "781 Franklin Ave, Brooklyn", "whitespace": false }
// response
{ "tokens": [ { "token": "781", "offset": 0, "length": 3, "type": "numeric" }, { "token": "Franklin", "offset": 4, "length": 8, "type": "word" }, "..." ] }
```

### `method: "normalize_string"`

`string_options` is a partial set of libpostal's string-normalization switches
(`latin_ascii`, `transliterate`, `strip_accents`, `decompose`, `lowercase`,
`trim`, `replace_hyphens`, `compose`, `simple_latin_ascii`, `replace_numex`).

```jsonc
// request
{ "method": "normalize_string", "address": "781 Franklin Ave, Brooklyn, NY 11238", "languages": ["en"], "string_options": { "lowercase": true } }
// response
{ "normalized": "781 franklin ave brooklyn ny 11238" }
```

### `method: "normalized_tokens"`

Tokenizes and normalizes in one go. Accepts the same `string_options` as
`normalize_string` plus per-token `token_options` (`replace_hyphens`,
`delete_hyphens`, `delete_final_period`, `delete_acronym_periods`,
`drop_english_possessives`, `delete_other_apostrophe`,
`split_alpha_from_numeric`, `replace_digits`, `replace_numeric_token_letters`,
`replace_numeric_hyphens`).

```jsonc
// request
{ "method": "normalized_tokens", "address": "781 Franklin Ave", "languages": ["en"], "whitespace": false, "string_options": { "lowercase": true }, "token_options": { "delete_final_period": true } }
// response
{ "tokens": [ { "token": "781", "offset": 0, "length": 3, "type": "numeric" }, { "token": "franklin", "offset": 4, "length": 8, "type": "word" }, { "token": "ave", "offset": 13, "length": 3, "type": "word" } ] }
```

### `method: "near_dupe_hashes"`

Blocking keys for a parsed address. `options` is a partial set of
`with_name`, `with_address`, `with_unit`, `with_city_or_equivalent`,
`with_small_containing_boundaries`, `with_postal_code`, `with_latlon`,
`latitude`, `longitude`, `geohash_precision`, `name_and_address_keys`,
`name_only_keys`, `address_only_keys`.

```jsonc
// request
{ "method": "near_dupe_hashes", "components": [ { "label": "house_number", "value": "781" }, { "label": "road", "value": "franklin ave" } ], "languages": ["en"], "options": { "with_address": true } }
// response
{ "hashes": ["act|781 franklin ave|dr5rs", "act|781 franklin avenue|dr5rs", "anb|franklin|dr5rs"] }
```

### `method: "duplicate"`

Compares one component of two records. `component` is one of `name`, `street`,
`house_number`, `po_box`, `unit`, `floor`, `postal_code`. `status` is the
`libpostal_duplicate_status_t` name (`null`, `non_duplicate`,
`possible_duplicate_needs_review`, `likely_duplicate`, `exact_duplicate`) and
`value` its numeric code.

```jsonc
// request
{ "method": "duplicate", "component": "street", "value1": "Main St", "value2": "Main Street", "languages": ["en"] }
// response
{ "status": "exact_duplicate", "value": 9 }
```

### `method: "toponym_duplicate"`

Same response as `duplicate`, comparing two parsed places.

```jsonc
// request
{ "method": "toponym_duplicate", "components1": [ { "label": "city", "value": "brooklyn" } ], "components2": [ { "label": "city", "value": "brooklyn" } ], "languages": ["en"] }
// response
{ "status": "exact_duplicate", "value": 9 }
```

### `method: "fuzzy_duplicate"`

Token-set comparison for `name` or `street`. `scores1`/`scores2` are optional
per-token weights (omitted or short means "weight equally"); the two thresholds
default to libpostal's.

```jsonc
// request
{ "method": "fuzzy_duplicate", "component": "name", "tokens1": ["franklin", "ave"], "tokens2": ["franklin", "avenue"], "scores1": [1, 1], "scores2": [1, 1], "languages": ["en"], "needs_review_threshold": 0.7, "likely_dupe_threshold": 0.9 }
// response
{ "status": "exact_duplicate", "value": 9, "similarity": 1.0 }
```

Every response also carries an `_emulation` block echoing the request and the
active preset.

## Admin page (server operators only)

`server/admin.html` is part of the server, served at `/admin.html`. It is **not**
reachable from the user-facing UI. It lists the presets in `server/presets.json`
per method plus a **Custom JSON** box. "Save" writes the choice to
`server/state.json`; the next API call uses it immediately.

## Swapping in the real libpostal

Replace the `POST /api/postal` handler in `server/server.js` with a dispatch on
`method` into a real libpostal binding (e.g. `node-postal`). The wire contract
above is all the UI depends on.
