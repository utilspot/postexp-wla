import { useState } from 'react';
import { DedupePanel } from './components/DedupePanel';
import { ExpandPanel } from './components/ExpandPanel';
import { LanguagePanel } from './components/LanguagePanel';
import { ParsePanel } from './components/ParsePanel';
import { TokensPanel } from './components/TokensPanel';

type Tab = 'expand' | 'parse' | 'language' | 'tokens' | 'dedupe';

const TABS: { key: Tab; label: string }[] = [
  { key: 'expand', label: 'Expand' },
  { key: 'parse', label: 'Parse' },
  { key: 'language', label: 'Language' },
  { key: 'tokens', label: 'Tokens' },
  { key: 'dedupe', label: 'Dedupe' },
];

const PANELS: Record<Tab, () => JSX.Element> = {
  expand: ExpandPanel,
  parse: ParsePanel,
  language: LanguagePanel,
  tokens: TokensPanel,
  dedupe: DedupePanel,
};

/**
 * The app is served from the site root unless it was built with an explicit
 * `--base-url`; only then is there somewhere else to go "home" to. Vite's
 * default (relative `./`) counts as root: the page could be anywhere.
 */
const BASE_URL = import.meta.env.BASE_URL;
const SHOW_HOME = BASE_URL !== '/' && BASE_URL !== './';

export function App() {
  const [tab, setTab] = useState<Tab>('expand');

  return (
    <div className="app">
      <header className="hero">
        {SHOW_HOME && (
          <a className="home-link" href="/" aria-label="Home">
            <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
              <path d="M3 11.5 12 4l9 7.5" />
              <path d="M5 10v10h5v-6h4v6h5V10" />
            </svg>
            <span>Home</span>
          </a>
        )}
        <div className="hero__inner">
          <h1 className="brand">
            <img src="./favicon.svg" width={40} height={40} alt="" />
            <span>Postal Explorer</span>
          </h1>
          <p>
            Take an address apart and see how libpostal reads it — its canonical
            forms, its structured components, the language it is written in, the
            tokens underneath, and whether two records describe the same place.
          </p>

          <div className="switch" role="tablist" aria-label="Choose a tool">
            {TABS.map((t) => (
              <button
                key={t.key}
                role="tab"
                aria-selected={tab === t.key}
                className={tab === t.key ? 'switch__opt is-active' : 'switch__opt'}
                onClick={() => setTab(t.key)}
              >
                {t.label}
              </button>
            ))}
          </div>
        </div>
      </header>

      <main className="container">
        {(() => {
          const Panel = PANELS[tab];
          return <Panel />;
        })()}
      </main>

      <footer className="site-footer">
        <span>
          Copyright © 2026 · MIT · <a href={__HOMEPAGE__}>GitHub</a>
        </span>
      </footer>
    </div>
  );
}
