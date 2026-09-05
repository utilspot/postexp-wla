import type {
  ClassifyLanguageRequest,
  ClassifyLanguageResponse,
  DuplicateRequest,
  DuplicateResponse,
  ExpandRequest,
  ExpandResponse,
  FuzzyDuplicateRequest,
  FuzzyDuplicateResponse,
  NearDupeHashesRequest,
  NearDupeHashesResponse,
  NormalizeStringRequest,
  NormalizeStringResponse,
  NormalizedTokensRequest,
  NormalizedTokensResponse,
  ParseRequest,
  ParseResponse,
  PlaceLanguagesRequest,
  PlaceLanguagesResponse,
  TokenizeRequest,
  TokenizeResponse,
  ToponymDuplicateRequest,
  ToponymDuplicateResponse,
} from './types';

/** Same-origin by default; override with VITE_API_BASE for split dev servers. */
export const API_BASE: string = import.meta.env.VITE_API_BASE ?? '';

/** Every libpostal operation goes through this one endpoint. */
const API_PATH = '/api/postal';

async function postJSON<TReq, TRes>(path: string, body: TReq): Promise<TRes> {
  let res: Response;
  try {
    res = await fetch(`${API_BASE}${path}`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Accept: 'application/json',
      },
      body: JSON.stringify(body),
    });
  } catch {
    throw new Error(
      `Could not reach the API at "${API_BASE || location.origin}${path}". ` +
        `Is the emulation server running (npm run server)?`,
    );
  }

  const text = await res.text();
  let data: unknown = null;
  if (text) {
    try {
      data = JSON.parse(text);
    } catch {
      throw new Error(
        `Expected JSON from ${path} but got (${res.status}): ${text.slice(0, 200)}`,
      );
    }
  }

  if (!res.ok) {
    const msg =
      data && typeof data === 'object' && 'error' in data
        ? String((data as { error: unknown }).error)
        : res.statusText || `HTTP ${res.status}`;
    throw new Error(msg);
  }

  return data as TRes;
}

export function expandAddress(req: ExpandRequest): Promise<ExpandResponse> {
  return postJSON<ExpandRequest, ExpandResponse>(API_PATH, req);
}

export function parseAddress(req: ParseRequest): Promise<ParseResponse> {
  return postJSON<ParseRequest, ParseResponse>(API_PATH, req);
}

export function classifyLanguage(
  req: ClassifyLanguageRequest,
): Promise<ClassifyLanguageResponse> {
  return postJSON<ClassifyLanguageRequest, ClassifyLanguageResponse>(API_PATH, req);
}

export function placeLanguages(
  req: PlaceLanguagesRequest,
): Promise<PlaceLanguagesResponse> {
  return postJSON<PlaceLanguagesRequest, PlaceLanguagesResponse>(API_PATH, req);
}

export function tokenize(req: TokenizeRequest): Promise<TokenizeResponse> {
  return postJSON<TokenizeRequest, TokenizeResponse>(API_PATH, req);
}

export function normalizeString(
  req: NormalizeStringRequest,
): Promise<NormalizeStringResponse> {
  return postJSON<NormalizeStringRequest, NormalizeStringResponse>(API_PATH, req);
}

export function normalizedTokens(
  req: NormalizedTokensRequest,
): Promise<NormalizedTokensResponse> {
  return postJSON<NormalizedTokensRequest, NormalizedTokensResponse>(API_PATH, req);
}

export function nearDupeHashes(
  req: NearDupeHashesRequest,
): Promise<NearDupeHashesResponse> {
  return postJSON<NearDupeHashesRequest, NearDupeHashesResponse>(API_PATH, req);
}

export function isDuplicate(req: DuplicateRequest): Promise<DuplicateResponse> {
  return postJSON<DuplicateRequest, DuplicateResponse>(API_PATH, req);
}

export function isToponymDuplicate(
  req: ToponymDuplicateRequest,
): Promise<ToponymDuplicateResponse> {
  return postJSON<ToponymDuplicateRequest, ToponymDuplicateResponse>(API_PATH, req);
}

export function isFuzzyDuplicate(
  req: FuzzyDuplicateRequest,
): Promise<FuzzyDuplicateResponse> {
  return postJSON<FuzzyDuplicateRequest, FuzzyDuplicateResponse>(API_PATH, req);
}
