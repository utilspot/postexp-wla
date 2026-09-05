import { useMemo, useState } from 'react';
import { expandAddress } from '../api';
import type { ExpandOptions, ExpandRequest, ExpandResponse } from '../types';
import {
  ADDRESS_COMPONENTS,
  EXPAND_OPTION_META,
  SAMPLE_ADDRESSES,
  defaultExpandOptions,
} from '../lib/libpostal';
import { JsonView } from './JsonView';
import { CopyButton } from './CopyButton';

export function ExpandPanel() {
  // The sample picker is a development aid; production builds start empty and
  // lean on the textarea placeholder instead.
  const [address, setAddress] = useState(import.meta.env.DEV ? SAMPLE_ADDRESSES[0] : '');
  const [languages, setLanguages] = useState('');
  const [components, setComponents] = useState<string[]>(['any']);
  const [options, setOptions] = useState<ExpandOptions>(defaultExpandOptions);

  const [rootForm, setRootForm] = useState(false);
  const [pending, setPending] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [response, setResponse] = useState<ExpandResponse | null>(null);

  const request = useMemo<ExpandRequest>(
    () => ({
      method: rootForm ? 'expand_root' : 'expand',
      address,
      languages: languages
        .split(',')
        .map((s) => s.trim().toLowerCase())
        .filter(Boolean),
      address_components: components,
      options,
    }),
    [rootForm, address, languages, components, options],
  );

  function toggleOption(key: keyof ExpandOptions) {
    setOptions((prev) => ({ ...prev, [key]: !prev[key] }));
  }

  function toggleComponent(name: string) {
    setComponents((prev) =>
      prev.includes(name) ? prev.filter((c) => c !== name) : [...prev, name],
    );
  }

  async function submit(event: React.FormEvent) {
    event.preventDefault();
    setPending(true);
    setError(null);
    try {
      setResponse(await expandAddress(request));
    } catch (err) {
      setResponse(null);
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setPending(false);
    }
  }

  return (
    <section className="tool">
      <form onSubmit={submit}>
        <div className="card">
          <label className="field">
            <span className="field__label">Address</span>
            <textarea
              rows={3}
              value={address}
              onChange={(e) => setAddress(e.target.value)}
              placeholder="123 Main St NW, Springfield, IL 62704"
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
            {pending ? 'Expanding…' : 'Expand address'}
          </button>
        </div>

        <details className="card options">
          <summary>
            Options <span className="muted">— fine-tune how the address is normalized</span>
          </summary>

          <div className="options__body">
            <label className="check">
              <input
                type="checkbox"
                checked={rootForm}
                onChange={(e) => setRootForm(e.target.checked)}
              />
              <span>
                Root expansions{' '}
                <span className="muted">— strip to the root form (expand_address_root)</span>
              </span>
            </label>

            <label className="field">
              <span className="field__label">Language hints</span>
              <input
                type="text"
                value={languages}
                onChange={(e) => setLanguages(e.target.value)}
                placeholder="Optional ISO codes, e.g. en, de — leave blank to auto-detect"
              />
            </label>

            <fieldset>
              <legend>Normalization</legend>
              <div className="checks">
                {EXPAND_OPTION_META.map((meta) => (
                  <label key={meta.key} className="check" title={meta.hint}>
                    <input
                      type="checkbox"
                      checked={options[meta.key]}
                      onChange={() => toggleOption(meta.key)}
                    />
                    <span>{meta.label}</span>
                  </label>
                ))}
              </div>
              <button
                type="button"
                className="btn btn--link"
                onClick={() => setOptions(defaultExpandOptions())}
              >
                Reset to defaults
              </button>
            </fieldset>

            <fieldset>
              <legend>Address components to expand</legend>
              <div className="checks checks--tight">
                {ADDRESS_COMPONENTS.map((name) => (
                  <label key={name} className="check">
                    <input
                      type="checkbox"
                      checked={components.includes(name)}
                      onChange={() => toggleComponent(name)}
                    />
                    <span>{name}</span>
                  </label>
                ))}
              </div>
            </fieldset>
          </div>
        </details>
      </form>

      <p className="tool__lead">
        Expansion rewrites an address into every canonical variant — resolving
        abbreviations (<em>St</em> → <em>Street</em>), numerals, accents and
        casing — so two ways of writing the same place can be matched.
      </p>

      {error && <p className="alert">{error}</p>}

      {response && (
        <div className="card results">
          <div className="results__head">
            <h2>
              {response.expansions.length}{' '}
              {response.expansions.length === 1 ? 'expansion' : 'expansions'}
            </h2>
          </div>

          {response.expansions.length === 0 ? (
            <p className="muted">No expansions were produced for this address.</p>
          ) : (
            <ul className="expansions">
              {response.expansions.map((exp, i) => (
                <li key={`${exp}-${i}`}>
                  <span>{exp}</span>
                  <CopyButton text={exp} />
                </li>
              ))}
            </ul>
          )}

          <JsonView value={response} />
        </div>
      )}
    </section>
  );
}
