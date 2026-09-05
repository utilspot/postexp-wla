import { useMemo, useState } from 'react';
import { classifyLanguage } from '../api';
import type { ClassifyLanguageRequest, ClassifyLanguageResponse } from '../types';
import { SAMPLE_ADDRESSES } from '../lib/libpostal';
import { JsonView } from './JsonView';

export function LanguagePanel() {
  // The sample picker is a development aid; production builds start empty and
  // lean on the textarea placeholder instead.
  const [address, setAddress] = useState(import.meta.env.DEV ? SAMPLE_ADDRESSES[0] : '');
  const [pending, setPending] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [response, setResponse] = useState<ClassifyLanguageResponse | null>(null);

  const request = useMemo<ClassifyLanguageRequest>(
    () => ({ method: 'classify_language', address }),
    [address],
  );

  async function submit(event: React.FormEvent) {
    event.preventDefault();
    setPending(true);
    setError(null);
    try {
      setResponse(await classifyLanguage(request));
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
          <label className="field">
            <span className="field__label">Address</span>
            <textarea
              rows={3}
              value={address}
              onChange={(e) => setAddress(e.target.value)}
              placeholder="Hauptstr. 5, 10827 Berlin, Deutschland"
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
            {pending ? 'Classifying…' : 'Classify language'}
          </button>
        </div>
      </form>

      <p className="tool__lead">
        Language classification guesses which languages an address is written in,
        with a confidence for each — the same detection expansion falls back on
        when you give it no language hint.
      </p>

      {error && <p className="alert">{error}</p>}

      {response && (
        <div className="card results">
          <div className="results__head">
            <h2>
              {response.languages.length}{' '}
              {response.languages.length === 1 ? 'language' : 'languages'}
            </h2>
          </div>

          {response.languages.length === 0 ? (
            <p className="muted">No language could be determined for this address.</p>
          ) : (
            <dl className="components">
              {response.languages.map((l) => (
                <div key={l.language} className="components__row">
                  <dt>
                    {l.language}
                    <code>{(l.probability * 100).toFixed(1)}%</code>
                  </dt>
                  <dd>
                    <div className="meter">
                      <div className="meter__fill" style={{ width: `${l.probability * 100}%` }} />
                    </div>
                  </dd>
                </div>
              ))}
            </dl>
          )}

          <JsonView value={response} />
        </div>
      )}
    </section>
  );
}
