import { useMemo, useState } from 'react';
import { parseAddress } from '../api';
import type { ParseRequest, ParseResponse } from '../types';
import { SAMPLE_ADDRESSES } from '../lib/libpostal';
import { JsonView } from './JsonView';

/** Human-friendly names for libpostal's component labels. */
const LABEL_NAMES: Record<string, string> = {
  house: 'Venue / building name',
  category: 'Category',
  near: 'Near',
  house_number: 'House number',
  road: 'Street',
  unit: 'Unit',
  level: 'Floor / level',
  staircase: 'Staircase',
  entrance: 'Entrance',
  po_box: 'PO box',
  postcode: 'Postcode',
  suburb: 'Suburb',
  city_district: 'City district',
  city: 'City',
  island: 'Island',
  state_district: 'State district',
  state: 'State / region',
  country_region: 'Country region',
  country: 'Country',
  world_region: 'World region',
};

export function ParsePanel() {
  // The sample picker is a development aid; production builds start empty and
  // lean on the textarea placeholder instead.
  const [address, setAddress] = useState(import.meta.env.DEV ? SAMPLE_ADDRESSES[0] : '');
  const [language, setLanguage] = useState('');
  const [country, setCountry] = useState('');

  const [pending, setPending] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [response, setResponse] = useState<ParseResponse | null>(null);

  const request = useMemo<ParseRequest>(() => {
    const req: ParseRequest = { method: 'parse', address };
    if (language.trim()) req.language = language.trim().toLowerCase();
    if (country.trim()) req.country = country.trim().toLowerCase();
    return req;
  }, [address, language, country]);

  async function submit(event: React.FormEvent) {
    event.preventDefault();
    setPending(true);
    setError(null);
    try {
      setResponse(await parseAddress(request));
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
            {pending ? 'Parsing…' : 'Parse address'}
          </button>
        </div>

        <details className="card options">
          <summary>
            Options <span className="muted">— optional hints for ambiguous addresses</span>
          </summary>
          <div className="options__body options__body--row">
            <label className="field">
              <span className="field__label">Language</span>
              <input
                type="text"
                value={language}
                onChange={(e) => setLanguage(e.target.value)}
                placeholder="e.g. en"
              />
            </label>
            <label className="field">
              <span className="field__label">Country</span>
              <input
                type="text"
                value={country}
                onChange={(e) => setCountry(e.target.value)}
                placeholder="e.g. gb"
              />
            </label>
          </div>
        </details>
      </form>

      <p className="tool__lead">
        Parsing splits a free-form address into labelled parts — house number,
        street, city, postcode, country and more — regardless of the country&apos;s
        address format.
      </p>

      {error && <p className="alert">{error}</p>}

      {response && (
        <div className="card results">
          <div className="results__head">
            <h2>
              {response.components.length}{' '}
              {response.components.length === 1 ? 'component' : 'components'}
            </h2>
          </div>

          {response.components.length === 0 ? (
            <p className="muted">No components were identified in this address.</p>
          ) : (
            <dl className="components">
              {response.components.map((c) => (
                <div key={`${c.label}-${c.value}`} className="components__row">
                  <dt>
                    {LABEL_NAMES[c.label] ?? c.label}
                    <code>{c.label}</code>
                  </dt>
                  <dd>{c.value}</dd>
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
