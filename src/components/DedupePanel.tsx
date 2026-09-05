import { useState } from 'react';
import { isDuplicate, isFuzzyDuplicate, nearDupeHashes } from '../api';
import type {
  DuplicateComponent,
  DuplicateResponse,
  FuzzyDuplicateResponse,
  NearDupeHashesResponse,
  ParsedComponent,
} from '../types';
import { JsonView } from './JsonView';

type Mode = 'duplicate' | 'fuzzy_duplicate' | 'near_dupe_hashes';

const MODES: { key: Mode; label: string; hint: string }[] = [
  { key: 'duplicate', label: 'Pairwise', hint: 'Compare two values exactly' },
  { key: 'fuzzy_duplicate', label: 'Fuzzy', hint: 'Compare weighted token sets' },
  { key: 'near_dupe_hashes', label: 'Blocking keys', hint: 'Hashes for candidate pairing' },
];

const COMPONENTS: DuplicateComponent[] = [
  'name',
  'street',
  'house_number',
  'po_box',
  'unit',
  'floor',
  'postal_code',
];

/** Colour-codes the four libpostal_duplicate_status_t outcomes. */
const STATUS_TONE: Record<string, string> = {
  exact_duplicate: 'is-exact',
  likely_duplicate: 'is-likely',
  possible_duplicate_needs_review: 'is-review',
  non_duplicate: 'is-none',
  null: 'is-none',
};

type Result = DuplicateResponse | FuzzyDuplicateResponse | NearDupeHashesResponse;

function isHashes(result: Result): result is NearDupeHashesResponse {
  return 'hashes' in result;
}

function isFuzzy(result: Result): result is FuzzyDuplicateResponse {
  return 'similarity' in result;
}

/** Parses the "label: value" lines the components textareas accept. */
function parseComponents(text: string): ParsedComponent[] {
  return text
    .split('\n')
    .map((line) => line.trim())
    .filter(Boolean)
    .map((line) => {
      const at = line.indexOf(':');
      if (at === -1) return { label: 'house', value: line };
      return { label: line.slice(0, at).trim(), value: line.slice(at + 1).trim() };
    })
    .filter((c) => c.label && c.value);
}

export function DedupePanel() {
  const [mode, setMode] = useState<Mode>('duplicate');
  const [component, setComponent] = useState<DuplicateComponent>('street');
  const [value1, setValue1] = useState(import.meta.env.DEV ? '123 Main St' : '');
  const [value2, setValue2] = useState(import.meta.env.DEV ? '123 Main Street' : '');
  const [components, setComponents] = useState(
    import.meta.env.DEV
      ? 'house_number: 781\nroad: Franklin Ave\ncity: Brooklyn\npostcode: 11238'
      : '',
  );
  const [pending, setPending] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [response, setResponse] = useState<Result | null>(null);

  async function submit(event: React.FormEvent) {
    event.preventDefault();
    setPending(true);
    setError(null);
    try {
      if (mode === 'duplicate') {
        setResponse(await isDuplicate({ method: 'duplicate', component, value1, value2 }));
      } else if (mode === 'fuzzy_duplicate') {
        setResponse(
          await isFuzzyDuplicate({
            method: 'fuzzy_duplicate',
            component: component === 'name' ? 'name' : 'street',
            tokens1: value1.split(/\s+/).filter(Boolean),
            tokens2: value2.split(/\s+/).filter(Boolean),
          }),
        );
      } else {
        setResponse(
          await nearDupeHashes({
            method: 'near_dupe_hashes',
            components: parseComponents(components),
          }),
        );
      }
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
      setResponse(null);
    } finally {
      setPending(false);
    }
  }

  const pairwise = mode !== 'near_dupe_hashes';
  const canSubmit = pairwise
    ? Boolean(value1.trim() && value2.trim())
    : parseComponents(components).length > 0;

  return (
    <section>
      <form onSubmit={submit}>
        <div className="card">
          <div className="modes">
            {MODES.map((m) => (
              <button
                key={m.key}
                type="button"
                className={mode === m.key ? 'mode is-active' : 'mode'}
                onClick={() => {
                  setMode(m.key);
                  setResponse(null);
                }}
              >
                <strong>{m.label}</strong>
                <span className="muted">{m.hint}</span>
              </button>
            ))}
          </div>

          {pairwise ? (
            <>
              <label className="field">
                <span className="field__label">Component</span>
                <select
                  value={component}
                  onChange={(e) => setComponent(e.target.value as DuplicateComponent)}
                >
                  {(mode === 'fuzzy_duplicate' ? ['name', 'street'] : COMPONENTS).map((c) => (
                    <option key={c} value={c}>
                      {c}
                    </option>
                  ))}
                </select>
              </label>

              <div className="options__body options__body--row">
                <label className="field">
                  <span className="field__label">Value 1</span>
                  <input
                    type="text"
                    value={value1}
                    onChange={(e) => setValue1(e.target.value)}
                    placeholder="123 Main St"
                    required
                  />
                </label>
                <label className="field">
                  <span className="field__label">Value 2</span>
                  <input
                    type="text"
                    value={value2}
                    onChange={(e) => setValue2(e.target.value)}
                    placeholder="123 Main Street"
                    required
                  />
                </label>
              </div>
            </>
          ) : (
            <label className="field">
              <span className="field__label">
                Components <span className="muted">— one “label: value” per line</span>
              </span>
              <textarea
                rows={5}
                value={components}
                onChange={(e) => setComponents(e.target.value)}
                placeholder={'house_number: 781\nroad: Franklin Ave\ncity: Brooklyn'}
                required
              />
            </label>
          )}

          <button type="submit" className="btn btn--primary" disabled={pending || !canSubmit}>
            {pending ? 'Comparing…' : MODES.find((m) => m.key === mode)?.label}
          </button>
        </div>
      </form>

      <p className="tool__lead">
        Deduplication decides whether two records describe the same place — either
        by comparing values directly, or by generating blocking keys that group
        candidates worth comparing.
      </p>

      {error && <p className="alert">{error}</p>}

      {response && (
        <div className="card results">
          {isHashes(response) ? (
            <>
              <div className="results__head">
                <h2>
                  {response.hashes.length} {response.hashes.length === 1 ? 'key' : 'keys'}
                </h2>
              </div>
              {response.hashes.length === 0 ? (
                <p className="muted">No blocking keys were produced.</p>
              ) : (
                <ul className="hashes">
                  {response.hashes.map((h) => (
                    <li key={h}>
                      <code>{h}</code>
                    </li>
                  ))}
                </ul>
              )}
            </>
          ) : (
            <>
              <div className="results__head">
                <h2>Verdict</h2>
              </div>
              <p className={`verdict ${STATUS_TONE[response.status] ?? 'is-none'}`}>
                {response.status.replace(/_/g, ' ')}
                <code>{response.value}</code>
              </p>
              {isFuzzy(response) && (
                <div className="components__row">
                  <dt>Similarity</dt>
                  <dd>
                    <div className="meter">
                      <div
                        className="meter__fill"
                        style={{ width: `${Math.max(0, Math.min(1, response.similarity)) * 100}%` }}
                      />
                    </div>
                    <span className="muted">{response.similarity.toFixed(3)}</span>
                  </dd>
                </div>
              )}
            </>
          )}

          <JsonView value={response} />
        </div>
      )}
    </section>
  );
}
