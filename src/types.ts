// Wire types shared between the UI and the JSON API.
// These mirror the two libpostal entry points: expand_address and parse_address.
// Both are served by a single POST endpoint, discriminated by `method`.

/** Boolean normalisation switches for libpostal_expand_address. */
export interface ExpandOptions {
  latin_ascii: boolean;
  transliterate: boolean;
  strip_accents: boolean;
  decompose: boolean;
  lowercase: boolean;
  trim_string: boolean;
  drop_english_possessives: boolean;
  delete_apostrophes: boolean;
  expand_numex: boolean;
  roman_numerals: boolean;
  replace_word_hyphens: boolean;
  delete_word_hyphens: boolean;
  replace_numeric_hyphens: boolean;
  delete_numeric_hyphens: boolean;
  split_alpha_from_numeric: boolean;
  delete_final_periods: boolean;
  delete_acronym_periods: boolean;
}

export interface ExpandRequest {
  /** Selects the operation on the shared /api/postal endpoint. */
  method: 'expand' | 'expand_root';
  address: string;
  /** ISO 639-1 language hints; empty = let libpostal detect. */
  languages: string[];
  /** Which address components expansion is allowed to touch (libpostal bitmask names). */
  address_components: string[];
  options: ExpandOptions;
}

export interface ExpandResponse {
  expansions: string[];
  _emulation?: EmulationMeta;
}

/** One labelled span from parse_address, in the order libpostal emits them. */
export interface ParsedComponent {
  label: string;
  value: string;
}

export interface ParseRequest {
  /** Selects the operation on the shared /api/postal endpoint. */
  method: 'parse';
  address: string;
  /** Optional ISO 639-1 language hint. */
  language?: string;
  /** Optional ISO 3166-1 alpha-2 country hint. */
  country?: string;
}

export interface ParseResponse {
  components: ParsedComponent[];
  _emulation?: EmulationMeta;
}

export interface EmulationMeta {
  server: 'libpostal-emulation';
  endpoint: string;
  mode: 'preset' | 'custom';
  presetId: string | null;
  receivedRequest: unknown;
}

export interface ApiError {
  error: string;
}

/* ---------------------------------------------------------------- language */

export interface ClassifyLanguageRequest {
  method: 'classify_language';
  address: string;
}

export interface LanguageScore {
  language: string;
  probability: number;
}

export interface ClassifyLanguageResponse {
  languages: LanguageScore[];
  _emulation?: EmulationMeta;
}

export interface PlaceLanguagesRequest {
  method: 'place_languages';
  components: ParsedComponent[];
}

export interface PlaceLanguagesResponse {
  languages: string[];
  _emulation?: EmulationMeta;
}

/* ------------------------------------------------- tokens & normalization */

/** Bit switches for libpostal_normalize_string. */
export interface NormalizeStringOptions {
  latin_ascii: boolean;
  transliterate: boolean;
  strip_accents: boolean;
  decompose: boolean;
  lowercase: boolean;
  trim: boolean;
  replace_hyphens: boolean;
  compose: boolean;
  simple_latin_ascii: boolean;
  replace_numex: boolean;
}

/** Bit switches applied per token by libpostal_normalized_tokens. */
export interface NormalizeTokenOptions {
  replace_hyphens: boolean;
  delete_hyphens: boolean;
  delete_final_period: boolean;
  delete_acronym_periods: boolean;
  drop_english_possessives: boolean;
  delete_other_apostrophe: boolean;
  split_alpha_from_numeric: boolean;
  replace_digits: boolean;
  replace_numeric_token_letters: boolean;
  replace_numeric_hyphens: boolean;
}

export interface TokenizeRequest {
  method: 'tokenize';
  address: string;
  /** Split on whitespace only, skipping the full scanner. */
  whitespace?: boolean;
}

/** One token span, with the libpostal token-type name. */
export interface Token {
  token: string;
  offset: number;
  length: number;
  type: string;
}

export interface TokenizeResponse {
  tokens: Token[];
  _emulation?: EmulationMeta;
}

export interface NormalizeStringRequest {
  method: 'normalize_string';
  address: string;
  languages?: string[];
  string_options?: Partial<NormalizeStringOptions>;
}

export interface NormalizeStringResponse {
  normalized: string;
  _emulation?: EmulationMeta;
}

export interface NormalizedTokensRequest {
  method: 'normalized_tokens';
  address: string;
  languages?: string[];
  whitespace?: boolean;
  string_options?: Partial<NormalizeStringOptions>;
  token_options?: Partial<NormalizeTokenOptions>;
}

export interface NormalizedTokensResponse {
  tokens: Token[];
  _emulation?: EmulationMeta;
}

/* ------------------------------------------------------------- deduplication */

/** Blocking-key options for libpostal_near_dupe_hashes. */
export interface NearDupeOptions {
  with_name: boolean;
  with_address: boolean;
  with_unit: boolean;
  with_city_or_equivalent: boolean;
  with_small_containing_boundaries: boolean;
  with_postal_code: boolean;
  with_latlon: boolean;
  latitude: number;
  longitude: number;
  geohash_precision: number;
  name_and_address_keys: boolean;
  name_only_keys: boolean;
  address_only_keys: boolean;
}

export interface NearDupeHashesRequest {
  method: 'near_dupe_hashes';
  components: ParsedComponent[];
  languages?: string[];
  options?: Partial<NearDupeOptions>;
}

export interface NearDupeHashesResponse {
  hashes: string[];
  _emulation?: EmulationMeta;
}

/** libpostal_duplicate_status_t, by name and by its numeric value. */
export type DuplicateStatusName =
  | 'null'
  | 'non_duplicate'
  | 'possible_duplicate_needs_review'
  | 'likely_duplicate'
  | 'exact_duplicate';

/** Components with a pairwise comparison of their own. */
export type DuplicateComponent =
  | 'name'
  | 'street'
  | 'house_number'
  | 'po_box'
  | 'unit'
  | 'floor'
  | 'postal_code';

export interface DuplicateRequest {
  method: 'duplicate';
  component: DuplicateComponent;
  value1: string;
  value2: string;
  languages?: string[];
}

export interface DuplicateResponse {
  status: DuplicateStatusName;
  value: number;
  _emulation?: EmulationMeta;
}

export interface ToponymDuplicateRequest {
  method: 'toponym_duplicate';
  components1: ParsedComponent[];
  components2: ParsedComponent[];
  languages?: string[];
}

export type ToponymDuplicateResponse = DuplicateResponse;

export interface FuzzyDuplicateRequest {
  method: 'fuzzy_duplicate';
  component: 'name' | 'street';
  tokens1: string[];
  tokens2: string[];
  /** Per-token weights; omitted or short means "weight equally". */
  scores1?: number[];
  scores2?: number[];
  languages?: string[];
  needs_review_threshold?: number;
  likely_dupe_threshold?: number;
}

export interface FuzzyDuplicateResponse extends DuplicateResponse {
  similarity: number;
}
