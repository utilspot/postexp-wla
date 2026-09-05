#include "config.h"

#define NQ_LOG_TAG "libpostal"

#include <libnetq/Log.h>
#include <libnetq/String.h>
#include <libnetq/Library.h>
#include <libnetq/fs/Path.h>
#include <libnetq/Env.h>
#include <libnetq/ErrorCode.h>
#include <libnetq/http/HttpHeader.h>
#include <libnetq/http/HttpMethod.h>
#include <libnetq/http/HttpStatus.h>
#include <libnetq/http/MediaType.h>
#include <libnetq/Module.h>
#include <libnetq/Malloc.h>
#include <libnetq/Mutex.h>
#include <libnetq/ByteBuffer.h>
#include <libnetq/JSON.h>
#include <libnetq/http/HttpRequest.h>
#include <libnetq/web/WebRequest.h>
#include <libnetq/web/WebResponse.h>
#include <libnetq/web/WebServer.h>
#include <libnetq/web/WebManifest.h>

#include <libpostal/libpostal.h>

/* Largest JSON body accepted on the endpoint. */
#define POSTEXP_REQUEST_BODY_MAX (64 * 1024)

/* Overrides the model directory resolved relative to this module. */
#define POSTEXP_DATA_DIR_ENV "POSTEXP_DATA_DIR"

  /* libpostal keeps global state, so one request is inside it at a time. */
static NQ_MUTEX_DEFINE(s_libpostalLock);

typedef struct WebPostexpExecutor WebPostexpExecutor;
struct WebPostexpExecutor {
  NQWebExecutor executor;
  NQWebManifestListeners manifestListeners;
  struct NQWebRequestListener postalListener;
};

/* Accumulate-and-decode plumbing for the endpoint's JSON body. */
typedef struct RequestContext RequestContext;
struct RequestContext {
  NQByteBuffer body;
  bool tooLarge;
};

static bool responseJsonWrite(void* userdata, const char* characters, size_t size)
{
  NQWebResponse* response = (NQWebResponse*)userdata;
  return NQWebResponse_write(response, characters, size) >= 0;
}

/* { "error": "..." } — the shape the client's api.ts unwraps for its messages. */
static int responseJsonError(NQJSONWriter* writer, int status, const char* message)
{
  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyString(writer, "error", message);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);
  return status;
}

/* Treats a missing key and an empty string alike: both mean "no hint". */
static const char* optionalString(const NQJSON* json, const char* key)
{
  const char* value = NULL;
  if (!NQJSON_objectGetString(json, key, &value))
    return NULL;
  if (value == NULL || *value == '\0')
    return NULL;
  return value;
}

static int requestBodyInit(NQWebRequest* request, void* data)
{
  RequestContext* ctx = (RequestContext*)NQMalloc(sizeof(*ctx));
  if (ctx == NULL)
    return -NQ_ENOMEM;

  ctx->tooLarge = false;
  NQByteBuffer_init(&ctx->body);

  request->userdata = ctx;
  return 0;
}

static size_t requestBodyReceive(NQWebRequest* request, const char* data, size_t size)
{
  RequestContext* ctx = (RequestContext*)request->userdata;

  /* Drain oversized bodies rather than aborting, so the handler can answer in JSON. */
  if (ctx->tooLarge)
    return size;

  if (NQByteBuffer_size(&ctx->body) + size > POSTEXP_REQUEST_BODY_MAX) {
    ctx->tooLarge = true;
    NQByteBuffer_clear(&ctx->body);
    return size;
  }

  (void)NQByteBuffer_append(&ctx->body, (const uint8_t*)data, size);
  return size;
}

/*
 * Decodes the accumulated body into a JSON object. On failure it writes the error
 * response itself, reports the status through *status, and returns NULL.
 */
static NQJSON* requestBodyDecode(RequestContext* ctx, NQJSONWriter* writer, int* status)
{
  if (ctx->tooLarge) {
    *status = responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "Request body is too large");
    return NULL;
  }

  if (NQByteBuffer_isEmpty(&ctx->body)) {
    *status = responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "Request body must be a JSON object");
    return NULL;
  }

  NQJSON* root = NQJSON_parse2((const char*)NQByteBuffer_data(&ctx->body), NQByteBuffer_size(&ctx->body));
  if (root == NULL) {
    *status = responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "Request body must be valid JSON");
    return NULL;
  }

  if (!NQJSON_isObject(root)) {
    NQJSON_release(root);
    *status = responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "Request body must be a JSON object");
    return NULL;
  }

  return root;
}

/* The "parse" method. `root` stays owned by the caller. */
static int methodParse(const NQJSON* root, NQJSONWriter* writer)
{
  const char* address = optionalString(root, "address");
  if (address == NULL)
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"address\" must be a non-empty string");

  const char* language = optionalString(root, "language");
  const char* country = optionalString(root, "country");

  char* addressCopy = NQCStrDuplicate(address);
  char* languageCopy = language ? NQCStrDuplicate(language) : NULL;
  char* countryCopy = country ? NQCStrDuplicate(country) : NULL;

  if (addressCopy == NULL || (language && languageCopy == NULL) || (country && countryCopy == NULL)) {
    NQCStrFree(addressCopy);
    NQCStrFree(languageCopy);
    NQCStrFree(countryCopy);
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Out of memory");
  }

  libpostal_address_parser_options_t options = libpostal_get_address_parser_default_options();
  options.language = languageCopy;
  options.country = countryCopy;

  NQMutex_lock(&s_libpostalLock);
  libpostal_address_parser_response_t* parsed = libpostal_parse_address(addressCopy, options);
  NQMutex_unlock(&s_libpostalLock);

  NQCStrFree(addressCopy);
  NQCStrFree(languageCopy);
  NQCStrFree(countryCopy);

  if (parsed == NULL) {
    NQ_LOGE("libpostal_parse_address failed");
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Address parsing failed");
  }

  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyArrayBegin(writer, "components");
  for (size_t i = 0; i < parsed->num_components; ++i) {
    NQJSONWriter_writeObjectBegin(writer);
    NQJSONWriter_writeKeyString(writer, "label", parsed->labels[i]);
    NQJSONWriter_writeKeyString(writer, "value", parsed->components[i]);
    NQJSONWriter_writeObjectEnd(writer);
  }
  NQJSONWriter_writeArrayEnd(writer);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);

  libpostal_address_parser_response_destroy(parsed);

  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

static void requestBodyRelease(NQWebRequest* request)
{
  RequestContext* ctx = (RequestContext*)request->userdata;
  if (ctx == NULL)
    return;
  NQByteBuffer_finalize(&ctx->body);
  NQFree(ctx);
  request->userdata = NULL;
}

/*
 * The client's `address_components` names, mapped to expand_address's bitmask.
 * Note libpostal 1.1 has no "country" bit — see ADDRESS_COMPONENTS in
 * src/lib/libpostal.ts, which offers one.
 */
static const struct {
  const char* name;
  uint16_t bit;
} kAddressComponents[] = {
  { "any",          LIBPOSTAL_ADDRESS_ANY },
  { "name",         LIBPOSTAL_ADDRESS_NAME },
  { "house_number", LIBPOSTAL_ADDRESS_HOUSE_NUMBER },
  { "street",       LIBPOSTAL_ADDRESS_STREET },
  { "unit",         LIBPOSTAL_ADDRESS_UNIT },
  { "level",        LIBPOSTAL_ADDRESS_LEVEL },
  { "staircase",    LIBPOSTAL_ADDRESS_STAIRCASE },
  { "entrance",     LIBPOSTAL_ADDRESS_ENTRANCE },
  { "category",     LIBPOSTAL_ADDRESS_CATEGORY },
  { "near",         LIBPOSTAL_ADDRESS_NEAR },
  { "toponym",      LIBPOSTAL_ADDRESS_TOPONYM },
  { "postal_code",  LIBPOSTAL_ADDRESS_POSTAL_CODE },
  { "po_box",       LIBPOSTAL_ADDRESS_PO_BOX },
};

/* Every switch in the client's ExpandOptions, in the order types.ts declares them. */
#define POSTEXP_EXPAND_OPTION_FIELDS(F) \
  F(latin_ascii)                          \
  F(transliterate)                        \
  F(strip_accents)                        \
  F(decompose)                            \
  F(lowercase)                            \
  F(trim_string)                          \
  F(drop_english_possessives)             \
  F(delete_apostrophes)                   \
  F(expand_numex)                         \
  F(roman_numerals)                       \
  F(replace_word_hyphens)                 \
  F(delete_word_hyphens)                  \
  F(replace_numeric_hyphens)              \
  F(delete_numeric_hyphens)               \
  F(split_alpha_from_numeric)             \
  F(delete_final_periods)                 \
  F(delete_acronym_periods)

/* Absent switches keep libpostal's default, so a partial "options" object is fine. */
static void expandOptionsApply(const NQJSON* json, libpostal_normalize_options_t* options)
{
  if (json == NULL || !NQJSON_isObject(json))
    return;

#define POSTEXP_EXPAND_OPTION_READ(field) \
  NQJSON_objectGetBool(json, #field, &options->field);

  POSTEXP_EXPAND_OPTION_FIELDS(POSTEXP_EXPAND_OPTION_READ)

#undef POSTEXP_EXPAND_OPTION_READ
}

/*
 * Folds the requested component names into a bitmask. Returns false and names the
 * offender in `unknown` if the client asked for something libpostal has no bit for.
 */
static bool expandComponentsApply(const NQJSON* json, uint16_t* mask, const char** unknown)
{
  if (json == NULL || !NQJSON_isArray(json))
    return true;

  size_t count = NQJSON_arraySize(json);
  if (count == 0)
    return true;

  uint16_t bits = 0;
  for (size_t i = 0; i < count; ++i) {
    const char* name = NULL;
    if (!NQJSON_arrayGetString(json, i, &name) || name == NULL) {
      *unknown = "(non-string)";
      return false;
    }

    size_t j = 0;
    for (; j < NQ_ARRAY_LENGTH(kAddressComponents); ++j) {
      if (NQStrcmp(name, kAddressComponents[j].name) == 0) {
        bits |= kAddressComponents[j].bit;
        break;
      }
    }

    if (j == NQ_ARRAY_LENGTH(kAddressComponents)) {
      *unknown = name;
      return false;
    }
  }

  *mask = bits;
  return true;
}

/* Builds the char** libpostal wants from the client's `languages` array. */
static char** languagesCreate(const NQJSON* json, size_t* count)
{
  *count = 0;

  if (json == NULL || !NQJSON_isArray(json))
    return NULL;

  size_t size = NQJSON_arraySize(json);
  if (size == 0)
    return NULL;

  char** languages = (char**)NQZeroMalloc(size * sizeof(*languages));
  if (languages == NULL)
    return NULL;

  size_t n = 0;
  for (size_t i = 0; i < size; ++i) {
    const char* language = NULL;
    if (!NQJSON_arrayGetString(json, i, &language) || language == NULL || *language == '\0')
      continue;

    languages[n] = NQCStrDuplicate(language);
    if (languages[n] == NULL)
      break;
    ++n;
  }

  if (n == 0) {
    NQFree(languages);
    return NULL;
  }

  *count = n;
  return languages;
}

static void languagesDestroy(char** languages, size_t count)
{
  if (languages == NULL)
    return;
  for (size_t i = 0; i < count; ++i)
    NQCStrFree(languages[i]);
  NQFree(languages);
}

/*
 * Shared by the "expand" and "expand_root" methods, which differ only in which
 * libpostal entry point consumes the identical options. `root` stays owned by
 * the caller.
 */
static int methodExpandCommon(const NQJSON* root, NQJSONWriter* writer, bool rootForm)
{
  const char* address = optionalString(root, "address");
  if (address == NULL)
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"address\" must be a non-empty string");

  libpostal_normalize_options_t options = libpostal_get_default_options();

  const char* unknown = NULL;
  if (!expandComponentsApply(NQJSON_objectGet(root, "address_components"), &options.address_components, &unknown)) {
    NQ_LOGW("unknown address component \"%s\"", unknown);
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "Unknown entry in \"address_components\"");
  }

  expandOptionsApply(NQJSON_objectGet(root, "options"), &options);

  char* addressCopy = NQCStrDuplicate(address);
  size_t numLanguages = 0;
  char** languages = languagesCreate(NQJSON_objectGet(root, "languages"), &numLanguages);

  if (addressCopy == NULL) {
    languagesDestroy(languages, numLanguages);
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Out of memory");
  }

  /* Left NULL, expand_address falls back to the language classifier. */
  options.languages = languages;
  options.num_languages = numLanguages;

  size_t numExpansions = 0;
  NQMutex_lock(&s_libpostalLock);
  char** expansions = rootForm
    ? libpostal_expand_address_root(addressCopy, options, &numExpansions)
    : libpostal_expand_address(addressCopy, options, &numExpansions);
  NQMutex_unlock(&s_libpostalLock);

  NQCStrFree(addressCopy);
  languagesDestroy(languages, numLanguages);

  if (expansions == NULL) {
    NQ_LOGE("libpostal_expand_address failed");
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Address expansion failed");
  }

  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyArrayBegin(writer, "expansions");
  for (size_t i = 0; i < numExpansions; ++i)
    NQJSONWriter_writeString(writer, expansions[i]);
  NQJSONWriter_writeArrayEnd(writer);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);

  libpostal_expansion_array_destroy(expansions, numExpansions);

  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

static int methodExpand(const NQJSON* root, NQJSONWriter* writer)
{
  return methodExpandCommon(root, writer, false);
}

static int methodExpandRoot(const NQJSON* root, NQJSONWriter* writer)
{
  return methodExpandCommon(root, writer, true);
}

/* ---------------------------------------------------------------- helpers */

/* Writes {"<key>": ["…", …]} for the char** arrays libpostal hands back. */
static int responseStringArray(NQJSONWriter* writer, const char* key, char** values, size_t count)
{
  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyArrayBegin(writer, key);
  for (size_t i = 0; i < count; ++i)
    NQJSONWriter_writeString(writer, values[i]);
  NQJSONWriter_writeArrayEnd(writer);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);
  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

/*
 * Splits the client's `components` — the same [{label, value}] shape the parse
 * method returns — into the parallel arrays the dedupe entry points want. The
 * strings stay owned by `root`; only the two vectors are allocated.
 */
static bool componentsCreate(const NQJSON* json, char*** labels, char*** values, size_t* count)
{
  *labels = NULL;
  *values = NULL;
  *count = 0;

  if (json == NULL || !NQJSON_isArray(json))
    return false;

  size_t size = NQJSON_arraySize(json);
  if (size == 0)
    return false;

  char** labelVec = (char**)NQZeroMalloc(size * sizeof(*labelVec));
  char** valueVec = (char**)NQZeroMalloc(size * sizeof(*valueVec));
  if (labelVec == NULL || valueVec == NULL) {
    NQFree(labelVec);
    NQFree(valueVec);
    return false;
  }

  size_t n = 0;
  for (size_t i = 0; i < size; ++i) {
    const NQJSON* item = NQJSON_arrayGet(json, i);
    const char* label = optionalString(item, "label");
    const char* value = optionalString(item, "value");
    if (label == NULL || value == NULL)
      continue;
    labelVec[n] = (char*)label;
    valueVec[n] = (char*)value;
    ++n;
  }

  if (n == 0) {
    NQFree(labelVec);
    NQFree(valueVec);
    return false;
  }

  *labels = labelVec;
  *values = valueVec;
  *count = n;
  return true;
}

/* Parallel string/score vectors for the fuzzy dedupe entry points. */
static bool tokenScoresCreate(const NQJSON* root, const char* tokensKey, const char* scoresKey,
                              char*** tokens, double** scores, size_t* count)
{
  *tokens = NULL;
  *scores = NULL;
  *count = 0;

  const NQJSON* tokensJson = NQJSON_objectGet(root, tokensKey);
  if (tokensJson == NULL || !NQJSON_isArray(tokensJson))
    return false;

  size_t size = NQJSON_arraySize(tokensJson);
  if (size == 0)
    return false;

  const NQJSON* scoresJson = NQJSON_objectGet(root, scoresKey);
  bool hasScores = scoresJson != NULL && NQJSON_isArray(scoresJson);

  char** tokenVec = (char**)NQZeroMalloc(size * sizeof(*tokenVec));
  double* scoreVec = (double*)NQZeroMalloc(size * sizeof(*scoreVec));
  if (tokenVec == NULL || scoreVec == NULL) {
    NQFree(tokenVec);
    NQFree(scoreVec);
    return false;
  }

  size_t n = 0;
  for (size_t i = 0; i < size; ++i) {
    const char* token = NULL;
    if (!NQJSON_arrayGetString(tokensJson, i, &token) || token == NULL || *token == '\0')
      continue;

    /* An absent or short scores array just means "weight every token equally". */
    double score = 1.0;
    if (hasScores)
      NQJSON_arrayGetDouble(scoresJson, i, &score);

    tokenVec[n] = (char*)token;
    scoreVec[n] = score;
    ++n;
  }

  if (n == 0) {
    NQFree(tokenVec);
    NQFree(scoreVec);
    return false;
  }

  *tokens = tokenVec;
  *scores = scoreVec;
  *count = n;
  return true;
}

/* ------------------------------------------------------- language methods */

/* The "classify_language" method. */
static int methodClassifyLanguage(const NQJSON* root, NQJSONWriter* writer)
{
  const char* address = optionalString(root, "address");
  if (address == NULL)
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"address\" must be a non-empty string");

  char* addressCopy = NQCStrDuplicate(address);
  if (addressCopy == NULL)
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Out of memory");

  NQMutex_lock(&s_libpostalLock);
  libpostal_language_classifier_response_t* result = libpostal_classify_language(addressCopy);
  NQMutex_unlock(&s_libpostalLock);

  NQCStrFree(addressCopy);

  if (result == NULL) {
    NQ_LOGE("libpostal_classify_language failed");
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Language classification failed");
  }

  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyArrayBegin(writer, "languages");
  for (size_t i = 0; i < result->num_languages; ++i) {
    NQJSONWriter_writeObjectBegin(writer);
    NQJSONWriter_writeKeyString(writer, "language", result->languages[i]);
    NQJSONWriter_writeKeyDouble(writer, "probability", result->probs[i]);
    NQJSONWriter_writeObjectEnd(writer);
  }
  NQJSONWriter_writeArrayEnd(writer);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);

  libpostal_language_classifier_response_destroy(result);

  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

/* The "place_languages" method: which languages a set of components is written in. */
static int methodPlaceLanguages(const NQJSON* root, NQJSONWriter* writer)
{
  char** labels;
  char** values;
  size_t count;
  if (!componentsCreate(NQJSON_objectGet(root, "components"), &labels, &values, &count))
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST,
                             "\"components\" must be a non-empty array of {label, value}");

  size_t numLanguages = 0;
  NQMutex_lock(&s_libpostalLock);
  char** languages = libpostal_place_languages(count, labels, values, &numLanguages);
  NQMutex_unlock(&s_libpostalLock);

  NQFree(labels);
  NQFree(values);

  if (languages == NULL)
    return responseStringArray(writer, "languages", NULL, 0);

  int status = responseStringArray(writer, "languages", languages, numLanguages);
  libpostal_expansion_array_destroy(languages, numLanguages);
  return status;
}

/* --------------------------------------------- tokenization / normalizing */

/* libpostal_token_t.type values, named for the wire. */
static const struct {
  uint16_t type;
  const char* name;
} kTokenTypes[] = {
  { LIBPOSTAL_TOKEN_TYPE_END,                "end" },
  { LIBPOSTAL_TOKEN_TYPE_WORD,               "word" },
  { LIBPOSTAL_TOKEN_TYPE_ABBREVIATION,       "abbreviation" },
  { LIBPOSTAL_TOKEN_TYPE_IDEOGRAPHIC_CHAR,   "ideographic_char" },
  { LIBPOSTAL_TOKEN_TYPE_HANGUL_SYLLABLE,    "hangul_syllable" },
  { LIBPOSTAL_TOKEN_TYPE_ACRONYM,            "acronym" },
  { LIBPOSTAL_TOKEN_TYPE_PHRASE,             "phrase" },
  { LIBPOSTAL_TOKEN_TYPE_EMAIL,              "email" },
  { LIBPOSTAL_TOKEN_TYPE_URL,                "url" },
  { LIBPOSTAL_TOKEN_TYPE_US_PHONE,           "us_phone" },
  { LIBPOSTAL_TOKEN_TYPE_INTL_PHONE,         "intl_phone" },
  { LIBPOSTAL_TOKEN_TYPE_NUMERIC,            "numeric" },
  { LIBPOSTAL_TOKEN_TYPE_ORDINAL,            "ordinal" },
  { LIBPOSTAL_TOKEN_TYPE_ROMAN_NUMERAL,      "roman_numeral" },
  { LIBPOSTAL_TOKEN_TYPE_IDEOGRAPHIC_NUMBER, "ideographic_number" },
  { LIBPOSTAL_TOKEN_TYPE_PERIOD,             "period" },
  { LIBPOSTAL_TOKEN_TYPE_EXCLAMATION,        "exclamation" },
  { LIBPOSTAL_TOKEN_TYPE_QUESTION_MARK,      "question_mark" },
  { LIBPOSTAL_TOKEN_TYPE_COMMA,              "comma" },
  { LIBPOSTAL_TOKEN_TYPE_COLON,              "colon" },
  { LIBPOSTAL_TOKEN_TYPE_SEMICOLON,          "semicolon" },
  { LIBPOSTAL_TOKEN_TYPE_PLUS,               "plus" },
  { LIBPOSTAL_TOKEN_TYPE_AMPERSAND,          "ampersand" },
  { LIBPOSTAL_TOKEN_TYPE_AT_SIGN,            "at_sign" },
  { LIBPOSTAL_TOKEN_TYPE_POUND,              "pound" },
  { LIBPOSTAL_TOKEN_TYPE_ELLIPSIS,           "ellipsis" },
  { LIBPOSTAL_TOKEN_TYPE_DASH,               "dash" },
  { LIBPOSTAL_TOKEN_TYPE_BREAKING_DASH,      "breaking_dash" },
  { LIBPOSTAL_TOKEN_TYPE_HYPHEN,             "hyphen" },
  { LIBPOSTAL_TOKEN_TYPE_PUNCT_OPEN,         "punct_open" },
  { LIBPOSTAL_TOKEN_TYPE_PUNCT_CLOSE,        "punct_close" },
  { LIBPOSTAL_TOKEN_TYPE_DOUBLE_QUOTE,       "double_quote" },
  { LIBPOSTAL_TOKEN_TYPE_SINGLE_QUOTE,       "single_quote" },
  { LIBPOSTAL_TOKEN_TYPE_OPEN_QUOTE,         "open_quote" },
  { LIBPOSTAL_TOKEN_TYPE_CLOSE_QUOTE,        "close_quote" },
  { LIBPOSTAL_TOKEN_TYPE_SLASH,              "slash" },
  { LIBPOSTAL_TOKEN_TYPE_BACKSLASH,          "backslash" },
  { LIBPOSTAL_TOKEN_TYPE_GREATER_THAN,       "greater_than" },
  { LIBPOSTAL_TOKEN_TYPE_LESS_THAN,          "less_than" },
  { LIBPOSTAL_TOKEN_TYPE_OTHER,              "other" },
  { LIBPOSTAL_TOKEN_TYPE_WHITESPACE,         "whitespace" },
  { LIBPOSTAL_TOKEN_TYPE_NEWLINE,            "newline" },
  { LIBPOSTAL_TOKEN_TYPE_INVALID_CHAR,       "invalid_char" },
};

static const char* tokenTypeName(uint16_t type)
{
  for (size_t i = 0; i < NQ_ARRAY_LENGTH(kTokenTypes); ++i) {
    if (kTokenTypes[i].type == type)
      return kTokenTypes[i].name;
  }
  return "unknown";
}

/* LIBPOSTAL_NORMALIZE_STRING_* bits, by the name the client sends. */
#define POSTEXP_STRING_OPTION_FIELDS(F)                              \
  F(latin_ascii,        LIBPOSTAL_NORMALIZE_STRING_LATIN_ASCII)        \
  F(transliterate,      LIBPOSTAL_NORMALIZE_STRING_TRANSLITERATE)      \
  F(strip_accents,      LIBPOSTAL_NORMALIZE_STRING_STRIP_ACCENTS)      \
  F(decompose,          LIBPOSTAL_NORMALIZE_STRING_DECOMPOSE)          \
  F(lowercase,          LIBPOSTAL_NORMALIZE_STRING_LOWERCASE)          \
  F(trim,               LIBPOSTAL_NORMALIZE_STRING_TRIM)               \
  F(replace_hyphens,    LIBPOSTAL_NORMALIZE_STRING_REPLACE_HYPHENS)    \
  F(compose,            LIBPOSTAL_NORMALIZE_STRING_COMPOSE)            \
  F(simple_latin_ascii, LIBPOSTAL_NORMALIZE_STRING_SIMPLE_LATIN_ASCII) \
  F(replace_numex,      LIBPOSTAL_NORMALIZE_STRING_REPLACE_NUMEX)

/* LIBPOSTAL_NORMALIZE_TOKEN_* bits, by the name the client sends. */
#define POSTEXP_TOKEN_OPTION_FIELDS(F)                                                \
  F(replace_hyphens,               LIBPOSTAL_NORMALIZE_TOKEN_REPLACE_HYPHENS)           \
  F(delete_hyphens,                LIBPOSTAL_NORMALIZE_TOKEN_DELETE_HYPHENS)            \
  F(delete_final_period,           LIBPOSTAL_NORMALIZE_TOKEN_DELETE_FINAL_PERIOD)       \
  F(delete_acronym_periods,        LIBPOSTAL_NORMALIZE_TOKEN_DELETE_ACRONYM_PERIODS)    \
  F(drop_english_possessives,      LIBPOSTAL_NORMALIZE_TOKEN_DROP_ENGLISH_POSSESSIVES)  \
  F(delete_other_apostrophe,       LIBPOSTAL_NORMALIZE_TOKEN_DELETE_OTHER_APOSTROPHE)   \
  F(split_alpha_from_numeric,      LIBPOSTAL_NORMALIZE_TOKEN_SPLIT_ALPHA_FROM_NUMERIC)  \
  F(replace_digits,                LIBPOSTAL_NORMALIZE_TOKEN_REPLACE_DIGITS)            \
  F(replace_numeric_token_letters, LIBPOSTAL_NORMALIZE_TOKEN_REPLACE_NUMERIC_TOKEN_LETTERS) \
  F(replace_numeric_hyphens,       LIBPOSTAL_NORMALIZE_TOKEN_REPLACE_NUMERIC_HYPHENS)

/*
 * Folds a {name: bool} object onto a bitmask. An absent object leaves the
 * caller's default alone; an absent key leaves that one bit alone.
 */
typedef struct NormalizeBit NormalizeBit;
struct NormalizeBit {
  const char* name;
  uint64_t bit;
};

static uint64_t normalizeBitsApply(const NQJSON* json, uint64_t defaults,
                                   const NormalizeBit* table, size_t tableSize)
{
  if (json == NULL || !NQJSON_isObject(json))
    return defaults;

  uint64_t bits = defaults;
  for (size_t i = 0; i < tableSize; ++i) {
    bool on = (bits & table[i].bit) != 0;
    if (!NQJSON_objectGetBool(json, table[i].name, &on))
      continue;
    if (on)
      bits |= table[i].bit;
    else
      bits &= ~table[i].bit;
  }
  return bits;
}

#define POSTEXP_BIT_ROW(name, bit) { #name, (uint64_t)(bit) },

static const NormalizeBit kStringOptionBits[] = {
  POSTEXP_STRING_OPTION_FIELDS(POSTEXP_BIT_ROW)
};

static const NormalizeBit kTokenOptionBits[] = {
  POSTEXP_TOKEN_OPTION_FIELDS(POSTEXP_BIT_ROW)
};

#undef POSTEXP_BIT_ROW

/* The "tokenize" method. */
static int methodTokenize(const NQJSON* root, NQJSONWriter* writer)
{
  const char* address = optionalString(root, "address");
  if (address == NULL)
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"address\" must be a non-empty string");

  bool whitespace = false;
  NQJSON_objectGetBool(root, "whitespace", &whitespace);

  char* addressCopy = NQCStrDuplicate(address);
  if (addressCopy == NULL)
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Out of memory");

  size_t count = 0;
  NQMutex_lock(&s_libpostalLock);
  libpostal_token_t* tokens = libpostal_tokenize(addressCopy, whitespace, &count);
  NQMutex_unlock(&s_libpostalLock);

  if (tokens == NULL) {
    NQCStrFree(addressCopy);
    NQ_LOGE("libpostal_tokenize failed");
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Tokenization failed");
  }

  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyArrayBegin(writer, "tokens");
  for (size_t i = 0; i < count; ++i) {
    NQJSONWriter_writeObjectBegin(writer);
    /* The token is a span of the input, so hand back the text as well. */
    NQJSONWriter_writeKeyString2(writer, "token", addressCopy + tokens[i].offset, tokens[i].len);
    NQJSONWriter_writeKeyUint64(writer, "offset", tokens[i].offset);
    NQJSONWriter_writeKeyUint64(writer, "length", tokens[i].len);
    NQJSONWriter_writeKeyString(writer, "type", tokenTypeName(tokens[i].type));
    NQJSONWriter_writeObjectEnd(writer);
  }
  NQJSONWriter_writeArrayEnd(writer);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);

  free(tokens);
  NQCStrFree(addressCopy);

  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

/* The "normalize_string" method. */
static int methodNormalizeString(const NQJSON* root, NQJSONWriter* writer)
{
  const char* address = optionalString(root, "address");
  if (address == NULL)
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"address\" must be a non-empty string");

  uint64_t options = normalizeBitsApply(NQJSON_objectGet(root, "string_options"),
                                        LIBPOSTAL_NORMALIZE_DEFAULT_STRING_OPTIONS,
                                        kStringOptionBits, NQ_ARRAY_LENGTH(kStringOptionBits));

  char* addressCopy = NQCStrDuplicate(address);
  size_t numLanguages = 0;
  char** languages = languagesCreate(NQJSON_objectGet(root, "languages"), &numLanguages);

  if (addressCopy == NULL) {
    languagesDestroy(languages, numLanguages);
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Out of memory");
  }

  NQMutex_lock(&s_libpostalLock);
  char* normalized = languages != NULL
    ? libpostal_normalize_string_languages(addressCopy, options, numLanguages, languages)
    : libpostal_normalize_string(addressCopy, options);
  NQMutex_unlock(&s_libpostalLock);

  NQCStrFree(addressCopy);
  languagesDestroy(languages, numLanguages);

  if (normalized == NULL) {
    NQ_LOGE("libpostal_normalize_string failed");
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Normalization failed");
  }

  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyString(writer, "normalized", normalized);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);

  free(normalized);

  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

/* The "normalized_tokens" method: tokenize and normalize in one pass. */
static int methodNormalizedTokens(const NQJSON* root, NQJSONWriter* writer)
{
  const char* address = optionalString(root, "address");
  if (address == NULL)
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"address\" must be a non-empty string");

  uint64_t stringOptions = normalizeBitsApply(NQJSON_objectGet(root, "string_options"),
                                              LIBPOSTAL_NORMALIZE_DEFAULT_STRING_OPTIONS,
                                              kStringOptionBits, NQ_ARRAY_LENGTH(kStringOptionBits));
  uint64_t tokenOptions = normalizeBitsApply(NQJSON_objectGet(root, "token_options"),
                                             LIBPOSTAL_NORMALIZE_DEFAULT_TOKEN_OPTIONS,
                                             kTokenOptionBits, NQ_ARRAY_LENGTH(kTokenOptionBits));

  bool whitespace = false;
  NQJSON_objectGetBool(root, "whitespace", &whitespace);

  char* addressCopy = NQCStrDuplicate(address);
  size_t numLanguages = 0;
  char** languages = languagesCreate(NQJSON_objectGet(root, "languages"), &numLanguages);

  if (addressCopy == NULL) {
    languagesDestroy(languages, numLanguages);
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Out of memory");
  }

  size_t count = 0;
  NQMutex_lock(&s_libpostalLock);
  libpostal_normalized_token_t* tokens = languages != NULL
    ? libpostal_normalized_tokens_languages(addressCopy, stringOptions, tokenOptions, whitespace,
                                            numLanguages, languages, &count)
    : libpostal_normalized_tokens(addressCopy, stringOptions, tokenOptions, whitespace, &count);
  NQMutex_unlock(&s_libpostalLock);

  NQCStrFree(addressCopy);
  languagesDestroy(languages, numLanguages);

  if (tokens == NULL) {
    NQ_LOGE("libpostal_normalized_tokens failed");
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Normalization failed");
  }

  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyArrayBegin(writer, "tokens");
  for (size_t i = 0; i < count; ++i) {
    NQJSONWriter_writeObjectBegin(writer);
    NQJSONWriter_writeKeyString(writer, "token", tokens[i].str);
    NQJSONWriter_writeKeyUint64(writer, "offset", tokens[i].token.offset);
    NQJSONWriter_writeKeyUint64(writer, "length", tokens[i].token.len);
    NQJSONWriter_writeKeyString(writer, "type", tokenTypeName(tokens[i].token.type));
    NQJSONWriter_writeObjectEnd(writer);
  }
  NQJSONWriter_writeArrayEnd(writer);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);

  for (size_t i = 0; i < count; ++i)
    free(tokens[i].str);
  free(tokens);

  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

/* ------------------------------------------------------------ deduplication */

/* Boolean switches on libpostal_near_dupe_hash_options_t. */
#define POSTEXP_NEAR_DUPE_OPTION_FIELDS(F) \
  F(with_name)                               \
  F(with_address)                            \
  F(with_unit)                               \
  F(with_city_or_equivalent)                 \
  F(with_small_containing_boundaries)        \
  F(with_postal_code)                        \
  F(with_latlon)                             \
  F(name_and_address_keys)                   \
  F(name_only_keys)                          \
  F(address_only_keys)

static void nearDupeOptionsApply(const NQJSON* json, libpostal_near_dupe_hash_options_t* options)
{
  if (json == NULL || !NQJSON_isObject(json))
    return;

#define POSTEXP_NEAR_DUPE_OPTION_READ(field) \
  NQJSON_objectGetBool(json, #field, &options->field);

  POSTEXP_NEAR_DUPE_OPTION_FIELDS(POSTEXP_NEAR_DUPE_OPTION_READ)

#undef POSTEXP_NEAR_DUPE_OPTION_READ

  NQJSON_objectGetDouble(json, "latitude", &options->latitude);
  NQJSON_objectGetDouble(json, "longitude", &options->longitude);

  int64_t precision = 0;
  if (NQJSON_objectGetInt64(json, "geohash_precision", &precision) && precision > 0)
    options->geohash_precision = (uint32_t)precision;
}

/* The "near_dupe_hashes" method: collision keys for blocking candidate pairs. */
static int methodNearDupeHashes(const NQJSON* root, NQJSONWriter* writer)
{
  char** labels;
  char** values;
  size_t count;
  if (!componentsCreate(NQJSON_objectGet(root, "components"), &labels, &values, &count))
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST,
                             "\"components\" must be a non-empty array of {label, value}");

  libpostal_near_dupe_hash_options_t options = libpostal_get_near_dupe_hash_default_options();
  nearDupeOptionsApply(NQJSON_objectGet(root, "options"), &options);

  size_t numLanguages = 0;
  char** languages = languagesCreate(NQJSON_objectGet(root, "languages"), &numLanguages);

  size_t numHashes = 0;
  NQMutex_lock(&s_libpostalLock);
  char** hashes = languages != NULL
    ? libpostal_near_dupe_hashes_languages(count, labels, values, options, numLanguages, languages, &numHashes)
    : libpostal_near_dupe_hashes(count, labels, values, options, &numHashes);
  NQMutex_unlock(&s_libpostalLock);

  NQFree(labels);
  NQFree(values);
  languagesDestroy(languages, numLanguages);

  if (hashes == NULL)
    return responseStringArray(writer, "hashes", NULL, 0);

  int status = responseStringArray(writer, "hashes", hashes, numHashes);
  libpostal_expansion_array_destroy(hashes, numHashes);
  return status;
}

static const char* duplicateStatusName(libpostal_duplicate_status_t status)
{
  switch (status) {
  case LIBPOSTAL_NON_DUPLICATE:                    return "non_duplicate";
  case LIBPOSTAL_POSSIBLE_DUPLICATE_NEEDS_REVIEW:  return "possible_duplicate_needs_review";
  case LIBPOSTAL_LIKELY_DUPLICATE:                 return "likely_duplicate";
  case LIBPOSTAL_EXACT_DUPLICATE:                  return "exact_duplicate";
  case LIBPOSTAL_NULL_DUPLICATE_STATUS:            break;
  }
  return "null";
}

/* The pairwise entry points, one per address component. */
typedef libpostal_duplicate_status_t (*DuplicateFn)(char*, char*, libpostal_duplicate_options_t);

static const struct {
  const char* name;
  DuplicateFn fn;
} kDuplicateComponents[] = {
  { "name",         libpostal_is_name_duplicate },
  { "street",       libpostal_is_street_duplicate },
  { "house_number", libpostal_is_house_number_duplicate },
  { "po_box",       libpostal_is_po_box_duplicate },
  { "unit",         libpostal_is_unit_duplicate },
  { "floor",        libpostal_is_floor_duplicate },
  { "postal_code",  libpostal_is_postal_code_duplicate },
};

static void writeDuplicateStatus(NQJSONWriter* writer, libpostal_duplicate_status_t status)
{
  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyString(writer, "status", duplicateStatusName(status));
  NQJSONWriter_writeKeyInt32(writer, "value", (int32_t)status);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);
}

/*
 * The "duplicate" method: `component` picks which of libpostal's pairwise
 * comparisons runs over `value1` and `value2`.
 */
static int methodDuplicate(const NQJSON* root, NQJSONWriter* writer)
{
  const char* component = optionalString(root, "component");
  if (component == NULL)
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"component\" must be a non-empty string");

  DuplicateFn fn = NULL;
  for (size_t i = 0; i < NQ_ARRAY_LENGTH(kDuplicateComponents); ++i) {
    if (NQStrcmp(component, kDuplicateComponents[i].name) == 0) {
      fn = kDuplicateComponents[i].fn;
      break;
    }
  }

  if (fn == NULL) {
    NQ_LOGW("unknown duplicate component \"%s\"", component);
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "Unknown \"component\"");
  }

  const char* value1 = optionalString(root, "value1");
  const char* value2 = optionalString(root, "value2");
  if (value1 == NULL || value2 == NULL)
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST,
                             "\"value1\" and \"value2\" must be non-empty strings");

  char* copy1 = NQCStrDuplicate(value1);
  char* copy2 = NQCStrDuplicate(value2);
  size_t numLanguages = 0;
  char** languages = languagesCreate(NQJSON_objectGet(root, "languages"), &numLanguages);

  if (copy1 == NULL || copy2 == NULL) {
    NQCStrFree(copy1);
    NQCStrFree(copy2);
    languagesDestroy(languages, numLanguages);
    return responseJsonError(writer, NQ_HTTP_INTERNAL_SERVER_ERROR, "Out of memory");
  }

  libpostal_duplicate_options_t options = languages != NULL
    ? libpostal_get_duplicate_options_with_languages(numLanguages, languages)
    : libpostal_get_default_duplicate_options();

  NQMutex_lock(&s_libpostalLock);
  libpostal_duplicate_status_t status = fn(copy1, copy2, options);
  NQMutex_unlock(&s_libpostalLock);

  NQCStrFree(copy1);
  NQCStrFree(copy2);
  languagesDestroy(languages, numLanguages);

  writeDuplicateStatus(writer, status);
  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

/* The "toponym_duplicate" method: compares two whole component sets. */
static int methodToponymDuplicate(const NQJSON* root, NQJSONWriter* writer)
{
  char** labels1;
  char** values1;
  size_t count1;
  if (!componentsCreate(NQJSON_objectGet(root, "components1"), &labels1, &values1, &count1))
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST,
                             "\"components1\" must be a non-empty array of {label, value}");

  char** labels2;
  char** values2;
  size_t count2;
  if (!componentsCreate(NQJSON_objectGet(root, "components2"), &labels2, &values2, &count2)) {
    NQFree(labels1);
    NQFree(values1);
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST,
                             "\"components2\" must be a non-empty array of {label, value}");
  }

  size_t numLanguages = 0;
  char** languages = languagesCreate(NQJSON_objectGet(root, "languages"), &numLanguages);

  libpostal_duplicate_options_t options = languages != NULL
    ? libpostal_get_duplicate_options_with_languages(numLanguages, languages)
    : libpostal_get_default_duplicate_options();

  NQMutex_lock(&s_libpostalLock);
  libpostal_duplicate_status_t status =
    libpostal_is_toponym_duplicate(count1, labels1, values1, count2, labels2, values2, options);
  NQMutex_unlock(&s_libpostalLock);

  NQFree(labels1);
  NQFree(values1);
  NQFree(labels2);
  NQFree(values2);
  languagesDestroy(languages, numLanguages);

  writeDuplicateStatus(writer, status);
  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

/*
 * The "fuzzy_duplicate" method: like "duplicate", but over weighted token
 * vectors, and it reports a similarity alongside the status.
 */
static int methodFuzzyDuplicate(const NQJSON* root, NQJSONWriter* writer)
{
  const char* component = optionalString(root, "component");
  if (component == NULL)
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"component\" must be a non-empty string");

  bool isName = NQStrcmp(component, "name") == 0;
  if (!isName && NQStrcmp(component, "street") != 0) {
    NQ_LOGW("unknown fuzzy duplicate component \"%s\"", component);
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST,
                             "Unknown \"component\", expected \"name\" or \"street\"");
  }

  char** tokens1;
  double* scores1;
  size_t count1;
  if (!tokenScoresCreate(root, "tokens1", "scores1", &tokens1, &scores1, &count1))
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"tokens1\" must be a non-empty array of strings");

  char** tokens2;
  double* scores2;
  size_t count2;
  if (!tokenScoresCreate(root, "tokens2", "scores2", &tokens2, &scores2, &count2)) {
    NQFree(tokens1);
    NQFree(scores1);
    return responseJsonError(writer, NQ_HTTP_BAD_REQUEST, "\"tokens2\" must be a non-empty array of strings");
  }

  size_t numLanguages = 0;
  char** languages = languagesCreate(NQJSON_objectGet(root, "languages"), &numLanguages);

  libpostal_fuzzy_duplicate_options_t options = languages != NULL
    ? libpostal_get_default_fuzzy_duplicate_options_with_languages(numLanguages, languages)
    : libpostal_get_default_fuzzy_duplicate_options();

  NQJSON_objectGetDouble(root, "needs_review_threshold", &options.needs_review_threshold);
  NQJSON_objectGetDouble(root, "likely_dupe_threshold", &options.likely_dupe_threshold);

  NQMutex_lock(&s_libpostalLock);
  libpostal_fuzzy_duplicate_status_t result = isName
    ? libpostal_is_name_duplicate_fuzzy(count1, tokens1, scores1, count2, tokens2, scores2, options)
    : libpostal_is_street_duplicate_fuzzy(count1, tokens1, scores1, count2, tokens2, scores2, options);
  NQMutex_unlock(&s_libpostalLock);

  NQFree(tokens1);
  NQFree(scores1);
  NQFree(tokens2);
  NQFree(scores2);
  languagesDestroy(languages, numLanguages);

  NQJSONWriter_writeObjectBegin(writer);
  NQJSONWriter_writeKeyString(writer, "status", duplicateStatusName(result.status));
  NQJSONWriter_writeKeyInt32(writer, "value", (int32_t)result.status);
  NQJSONWriter_writeKeyDouble(writer, "similarity", result.similarity);
  NQJSONWriter_writeObjectEnd(writer);
  NQJSONWriter_finalize(writer);

  return writer->hasError ? NQ_HTTP_INTERNAL_SERVER_ERROR : NQ_HTTP_OK;
}

/* Every operation the service exposes, by the "method" the client sends. */
typedef int (*MethodFn)(const NQJSON* root, NQJSONWriter* writer);

static const struct {
  const char* name;
  MethodFn fn;
} kMethods[] = {
  { "expand",            methodExpand },
  { "expand_root",       methodExpandRoot },
  { "parse",             methodParse },
  { "classify_language", methodClassifyLanguage },
  { "place_languages",   methodPlaceLanguages },
  { "tokenize",          methodTokenize },
  { "normalize_string",  methodNormalizeString },
  { "normalized_tokens", methodNormalizedTokens },
  { "near_dupe_hashes",  methodNearDupeHashes },
  { "duplicate",         methodDuplicate },
  { "toponym_duplicate", methodToponymDuplicate },
  { "fuzzy_duplicate",   methodFuzzyDuplicate },
};

static MethodFn methodFind(const char* name)
{
  for (size_t i = 0; i < NQ_ARRAY_LENGTH(kMethods); ++i) {
    if (NQStrcmp(name, kMethods[i].name) == 0)
      return kMethods[i].fn;
  }
  return NULL;
}

/*
 * The single endpoint behind every operation: one POST to POSTEXP_POSTAL_URL
 * carrying a "method" of "expand" or "parse", the rest of the body being that
 * method's own arguments.
 */
static int requestPostalHandler(NQWebRequest* request, NQWebResponse* response)
{
  RequestContext* ctx = (RequestContext*)request->userdata;

  NQWebResponse_setHeader(response, NQHTTP_HEADER_CONTENT_TYPE, NQ_MEDIATYPE_APPLICATION_JSON);

  NQJSONWriter writer;
  NQJSONWriter_init(&writer, &responseJsonWrite, response);

  int status = NQ_HTTP_OK;
  NQJSON* root = requestBodyDecode(ctx, &writer, &status);
  if (root == NULL)
    return status;

  const char* method = optionalString(root, "method");
  MethodFn fn = method != NULL ? methodFind(method) : NULL;

  if (fn == NULL) {
    if (method != NULL)
      NQ_LOGW("unknown method \"%s\"", method);
    status = responseJsonError(&writer, NQ_HTTP_BAD_REQUEST, "Unknown or missing \"method\"");
  }
  else {
    status = fn(root, &writer);
  }

  NQJSON_release(root);
  return status;
}

static const NQWebRequestOperations kPostalOps = {
  .init = requestBodyInit,
  .receive = requestBodyReceive,
  .handler = requestPostalHandler,
  .release = requestBodyRelease,
};

/*
 * The models live beside the module in the install tree (<prefix>/share/libpostal),
 * mirroring how the web assets are resolved. POSTEXP_DATA_DIR overrides it so an
 * uninstalled build can point at the staged download.
 */
static NQPath* resolveDataDir(void)
{
  char override[512];
  int len = NQEnvGet(POSTEXP_DATA_DIR_ENV, override, sizeof(override));
  if (len > 0 && (size_t)len < sizeof(override))
    return NQPath_join1(override);

  NQLibraryInfo info;
  if (NQLibraryInfoLoad(&info, &resolveDataDir) != 0)
    return NULL;

  NQPath* dataDir = NQPath_join2(info.filename, "../../" POSTEXP_DATA_SUBDIR);
  NQLibraryInfoFinalize(&info);
  return dataDir;
}

static int executorInit(NQWebExecutor* executor, void* data)
{
  NQ_UNUSED_PARAM(data);

  struct WebPostexpExecutor* postexp = (struct WebPostexpExecutor*)executor;

  NQLibraryInfo info;
  int ret = NQLibraryInfoLoad(&info, &executorInit);
  if (ret != 0)
    return ret;

  NQPath* manifest = NQPath_join3(info.filename, "../../" POSTEXP_ASSETS_DIR, NQ_WEBMANIFEST_FILE);
  NQLibraryInfoFinalize(&info);
  if (manifest == NULL) {
    return -NQ_ENOMEM;
  }

  ret = NQWebManifestListenersInit(executor, &postexp->manifestListeners, NQPath_characters(manifest));
  NQPath_destroy(manifest);
  if (ret != 0) {
    return ret;
  }

  ret = NQWebExecutor_addRequestListener(&postexp->executor, &postexp->postalListener, &kPostalOps, postexp, NQ_HTTP_POST, POSTEXP_POSTAL_URL);
  if (ret != 0) {
    NQWebManifestListenersFinalize(&postexp->executor, &postexp->manifestListeners);
    return ret;
  }

  return ret;
}

static void executorRelease(NQWebExecutor* executor)
{
  struct WebPostexpExecutor* postexp = (struct WebPostexpExecutor*)executor;
  NQWebExecutor_removeRequestListener(&postexp->executor, &postexp->postalListener);
  NQWebManifestListenersFinalize(&postexp->executor, &postexp->manifestListeners);
}

static struct NQWebExecutorOperations s_executorOps = {
  .name = "postexp",
  .init = executorInit,
  .release = executorRelease,
  .size = sizeof(struct WebPostexpExecutor),
};

static int moduleInit(NQContext* context)
{
  NQPath* dataDir = resolveDataDir();
  if (dataDir == NULL)
    return -NQ_ENOMEM;

  /* Copied inside libpostal via path_join, so the NQPath can go away right after. */
  char* characters = (char*)NQPath_characters(dataDir);

  if (!libpostal_setup_datadir(characters)) {
    NQ_LOGE("libpostal_setup_datadir failed, dir=%s", characters);
    NQPath_destroy(dataDir);
    return -NQ_EINVAL;
  }

  if (!libpostal_setup_parser_datadir(characters)) {
    NQ_LOGE("libpostal_setup_parser_datadir failed, dir=%s", characters);
    libpostal_teardown();
    NQPath_destroy(dataDir);
    return -NQ_EINVAL;
  }

  /* expand_address detects the language itself whenever the client sends none. */
  if (!libpostal_setup_language_classifier_datadir(characters)) {
    NQ_LOGE("libpostal_setup_language_classifier_datadir failed, dir=%s", characters);
    libpostal_teardown_parser();
    libpostal_teardown();
    NQPath_destroy(dataDir);
    return -NQ_EINVAL;
  }

  NQ_LOGI("libpostal models loaded, dir=%s", characters);
  NQPath_destroy(dataDir);

  NQWebExecutorRegister(&s_executorOps);
  return 0;
}

static void moduleExit(NQContext* context)
{
  NQWebExecutorUnregister(&s_executorOps);

  libpostal_teardown_language_classifier();
  libpostal_teardown_parser();
  libpostal_teardown();
}

NQ_MODULE_INIT(moduleInit);
NQ_MODULE_EXIT(moduleExit);
