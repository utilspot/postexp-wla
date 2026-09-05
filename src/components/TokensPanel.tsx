import { useState } from 'react';
import { normalizeString, normalizedTokens, tokenize } from '../api';
import type {
  NormalizeStringResponse,
  Token,
  TokenizeResponse,
  NormalizedTokensResponse,
} from '../types';
import { SAMPLE_ADDRESSES } from '../lib/libpostal';
import { JsonView } from './JsonView';

/** The three token-level entry points, which all take one address. */
type Mode = 'tokenize' | 'normalize_string' | 'normalized_tokens';

const MODES: { key: Mode; label: string; hint: string }[] = [
  { key: 'tokenize', label: 'Tokenize', hint: 'Split into typed token spans' },
  { key: 'normalize_string', label: 'Normalize string', hint: 'One canonical string' },
  {
    key: 'normalized_tokens',
    label: 'Normalized tokens',
    hint: 'Tokenize and normalize together',
  },
];

type Result = TokenizeResponse | NormalizeStringResponse | NormalizedTokensResponse;

function hasTokens(result: Result): result is TokenizeResponse | NormalizedTokensResponse {
  return 'tokens' in result;
}

function TokenTable({ tokens }: { tokens: Token[] }) {
  if (tokens.length === 0) return <p className="muted">No tokens were produced.</p>;
  return (
    <dl className="components">
      {tokens.map((t, i) => (
        <div key={`${t.offset}-${i}`} className="components__row">
          <dt>
            {t.token}
            <code>{t.type}</code>
          </dt>
          <dd className="muted">
            offset {t.offset}, length {t.length}
          </dd>
        </div>
      ))}
    </dl>
  );
}

export function TokensPanel() {
  const [mode, setMode] = useState<Mode>('tokenize');
  // The sample picker is a development aid; production builds start empty and
  // lean on the textarea placeholder instead.
  const [address, setAddress] = useState(import.meta.env.DEV ? SAMPLE_ADDRESSES[0] : '');
  const [languages, setLanguages] = useState('');
  const [whitespace, setWhitespace] = useState(false);
  const [pending, setPending] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [response, setResponse] = useState<Result | null>(null);

  async function submit(event: React.FormEvent) {
    event.preventDefault();
    setPending(true);
    setError(null);

    const langs = languages
      .split(',')
      .map((s) => s.trim().toLowerCase())
      .filter(Boolean);

    try {
      if (mode === 'tokenize') {
        setResponse(await tokenize({ method: 'tokenize', address, whitespace }));
      } else if (mode === 'normalize_string') {
        setResponse(
          await normalizeString({ method: 'normalize_string', address, languages: langs }),
        );
      } else {
        setResponse(
          await normalizedTokens({
            method: 'normalized_tokens',
            address,
            languages: langs,
            whitespace,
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

          <label className="field">
            <span className="field__label">Address</span>
            <textarea
              rows={3}
              value={address}
              onChange={(e) => setAddress(e.target.value)}
              placeholder="781 Franklin Ave, Crown Heights, Brooklyn, NY 11238"
              required
            />
          </label>

          {import.meta.env.DEV && (
            <div className="examples">
              <span>Try an example:</span>
              {SAMPLE_ADDRESSES.map((s) => (
                <button key={s} type="button" className="chip" onClick={() => setAddress(s)}>
                  {s.length > 34 ? `${s.slice(0, 34)}…` : s}
                </button>
              ))}
            </div>
          )}

          <button type="submit" className="btn btn--primary" disabled={pending || !address.trim()}>
            {pending ? 'Working…' : MODES.find((m) => m.key === mode)?.label}
          </button>
        </div>

        <details className="card options">
          <summary>
            Options <span className="muted">— language hints and tokenizer mode</span>
          </summary>
          <div className="options__body options__body--row">
            {mode !== 'tokenize' && (
              <label className="field">
                <span className="field__label">Languages</span>
                <input
                  type="text"
                  value={languages}
                  onChange={(e) => setLanguages(e.target.value)}
                  placeholder="comma separated, e.g. en, de"
                />
              </label>
            )}
            {mode !== 'normalize_string' && (
              <label className="check">
                <input
                  type="checkbox"
                  checked={whitespace}
                  onChange={(e) => setWhitespace(e.target.checked)}
                />
                <span>Split on whitespace only</span>
              </label>
            )}
          </div>
        </details>
      </form>

      <p className="tool__lead">
        The tokenizer splits an address into typed spans — words, numbers,
        abbreviations, punctuation — and normalization rewrites them into the
        canonical form libpostal matches on internally.
      </p>

      {error && <p className="alert">{error}</p>}

      {response && (
        <div className="card results">
          {hasTokens(response) ? (
            <>
              <div className="results__head">
                <h2>
                  {response.tokens.length}{' '}
                  {response.tokens.length === 1 ? 'token' : 'tokens'}
                </h2>
              </div>
              <TokenTable tokens={response.tokens} />
            </>
          ) : (
            <>
              <div className="results__head">
                <h2>Normalized</h2>
              </div>
              <p className="normalized">{response.normalized || <span className="muted">(empty)</span>}</p>
            </>
          )}

          <JsonView value={response} />
        </div>
      )}
    </section>
  );
}
