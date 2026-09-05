import type { ExpandOptions } from '../types';

export interface ExpandOptionMeta {
  key: keyof ExpandOptions;
  label: string;
  default: boolean;
  hint: string;
}

/**
 * Every boolean knob exposed by libpostal_expand_address, with defaults matching
 * libpostal_get_default_options().
 */
export const EXPAND_OPTION_META: ExpandOptionMeta[] = [
  { key: 'latin_ascii', label: 'Latin → ASCII', default: true, hint: 'Transliterate Latin characters to ASCII' },
  { key: 'transliterate', label: 'Transliterate', default: true, hint: 'Transliterate non-Latin scripts' },
  { key: 'strip_accents', label: 'Strip accents', default: true, hint: 'Remove diacritics / combining marks' },
  { key: 'decompose', label: 'Unicode decompose', default: true, hint: 'NFD-decompose composed characters' },
  { key: 'lowercase', label: 'Lowercase', default: true, hint: 'Lowercase the whole string' },
  { key: 'trim_string', label: 'Trim string', default: true, hint: 'Trim surrounding whitespace' },
  { key: 'drop_english_possessives', label: 'Drop English possessives', default: true, hint: "Strip trailing 's" },
  { key: 'delete_apostrophes', label: 'Delete apostrophes', default: true, hint: 'Remove apostrophes' },
  { key: 'expand_numex', label: 'Expand numeric expressions', default: true, hint: 'Spelled-out numbers ↔ digits (numex)' },
  { key: 'roman_numerals', label: 'Roman numerals', default: true, hint: 'Expand roman numerals' },
  { key: 'replace_word_hyphens', label: 'Replace word hyphens', default: true, hint: 'Hyphen → space variants for words' },
  { key: 'delete_word_hyphens', label: 'Delete word hyphens', default: true, hint: 'Hyphen → "" variants for words' },
  { key: 'replace_numeric_hyphens', label: 'Replace numeric hyphens', default: false, hint: 'Hyphen → space variants for numbers' },
  { key: 'delete_numeric_hyphens', label: 'Delete numeric hyphens', default: false, hint: 'Hyphen → "" variants for numbers' },
  { key: 'split_alpha_from_numeric', label: 'Split alpha from numeric', default: true, hint: 'e.g. "123A" → "123 A"' },
  { key: 'delete_final_periods', label: 'Delete final periods', default: true, hint: 'Strip trailing periods' },
  { key: 'delete_acronym_periods', label: 'Delete acronym periods', default: true, hint: 'e.g. "U.S.A." → "USA"' },
];

export function defaultExpandOptions(): ExpandOptions {
  const out = {} as ExpandOptions;
  for (const meta of EXPAND_OPTION_META) out[meta.key] = meta.default;
  return out;
}

/**
 * libpostal address-component bitmask names accepted by expand_address's
 * `address_components`. "any" is the default.
 */
export const ADDRESS_COMPONENTS: string[] = [
  'any',
  'name',
  'house_number',
  'street',
  'po_box',
  'unit',
  'level',
  'staircase',
  'entrance',
  'category',
  'near',
  'toponym',
  'postal_code',
  'country',
];

/**
 * Full set of labels parse_address can emit, roughly ordered from most specific
 * to least. Used to render a stable table even for partial results.
 */
export const PARSE_LABELS: string[] = [
  'house',
  'category',
  'near',
  'house_number',
  'road',
  'unit',
  'level',
  'staircase',
  'entrance',
  'po_box',
  'postcode',
  'suburb',
  'city_district',
  'city',
  'island',
  'state_district',
  'state',
  'country_region',
  'country',
  'world_region',
];

export const SAMPLE_ADDRESSES: string[] = [
  '781 Franklin Ave, Crown Heights, Brooklyn, NY 11238',
  'Flat 2, 221B Baker St, London NW1 6XE, United Kingdom',
  'Hauptstr. 5, 10827 Berlin, Deutschland',
  'Rue du Marché 12, 1204 Genève, Suisse',
  'PO Box 1234, Seattle, WA 98101',
  'The British Museum, Great Russell St, London WC1B 3DG',
];
