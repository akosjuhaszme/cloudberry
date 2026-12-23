#!/usr/bin/env bash
# Picks free non-Gemini models that answer right now, for when every Gemini
# model is overloaded (503) or out of quota (429). Used by aider-gemini.yml.
#
#   bash .github/scripts/ai-fallbacks.sh <out-file>
#
# For every provider whose key is set (GitHub repo secret), the first model of
# its preference list that the provider lists AND that answers a tiny test
# request is written to <out-file>, one litellm model name per line, in this
# order: Mistral, OpenRouter (free models only), Groq, BazaarLink (free only).
# Keys are sent in headers read from stdin, so they never show up in the log.
# Only zero-cost models are ever picked.
set -u
out="${1:?usage: ai-fallbacks.sh <out-file>}"
: > "$out"

# api_get <url> <key> -> body on stdout (empty on error)
api_get() {
  printf 'Authorization: Bearer %s\n' "$2" | curl -fsS --max-time 20 -H @- "$1" 2>/dev/null || true
}
# api_test <base-url> <key> <model> -> HTTP code
api_test() {
  local body
  body=$(printf '{"model":"%s","max_tokens":5,"messages":[{"role":"user","content":"Reply with OK"}]}' "$3")
  printf 'Authorization: Bearer %s\n' "$2" | curl -sS -o /dev/null -w '%{http_code}' --max-time 40 \
    -H @- -H 'Content-Type: application/json' -d "$body" "$1/chat/completions" 2>/dev/null || echo error
}
# ids <json> -> one model id per line
ids() { jq -r '.data[]?.id // empty' 2>/dev/null <<< "$1"; }

# pick <name> <litellm-prefix> <base-url> <key> <available-ids> <preferred...>
pick() {
  local name="$1" prefix="$2" base="$3" key="$4" avail="$5"; shift 5
  local m code tried=0
  for m in "$@"; do
    grep -qxF "$m" <<< "$avail" || continue
    tried=$((tried + 1)); [ "$tried" -gt 3 ] && break
    code=$(api_test "$base" "$key" "$m")
    if [ "$code" = "200" ]; then
      echo "[ok]   $name: $m"
      echo "$prefix$m" >> "$out"
      return 0
    fi
    echo "[skip] $name: $m -> HTTP $code"
    sleep 2
  done
  echo "[none] $name: no preferred model answered"
}

if [ -n "${MISTRAL_API_KEY:-}" ]; then
  avail=$(ids "$(api_get https://api.mistral.ai/v1/models "$MISTRAL_API_KEY")")
  pick Mistral mistral/ https://api.mistral.ai/v1 "$MISTRAL_API_KEY" "$avail" \
    devstral-medium-latest codestral-latest mistral-medium-latest mistral-large-latest devstral-small-latest mistral-small-latest
else echo "[--]   Mistral: MISTRAL_API_KEY not set"; fi

if [ -n "${OPENROUTER_API_KEY:-}" ]; then
  json=$(api_get https://openrouter.ai/api/v1/models "$OPENROUTER_API_KEY")
  avail=$(ids "$json" | grep ':free$' || true)
  # free models with a big context, newest-first as a last resort
  extra=$(jq -r '[.data[]? | select((.id|endswith(":free")) and (.context_length // 0) >= 64000)] | .[].id' <<< "$json" 2>/dev/null || true)
  # shellcheck disable=SC2086
  pick OpenRouter openrouter/ https://openrouter.ai/api/v1 "$OPENROUTER_API_KEY" "$avail" \
    qwen/qwen3-coder:free deepseek/deepseek-chat-v3.1:free moonshotai/kimi-k2:free z-ai/glm-4.5-air:free \
    openai/gpt-oss-120b:free deepseek/deepseek-r1-0528:free meta-llama/llama-3.3-70b-instruct:free $extra
else echo "[--]   OpenRouter: OPENROUTER_API_KEY not set"; fi

if [ -n "${GROQ_API_KEY:-}" ]; then
  avail=$(ids "$(api_get https://api.groq.com/openai/v1/models "$GROQ_API_KEY")")
  # Groq's free tier allows only ~6-12K tokens per minute per model, so big
  # requests may be refused (413/429); it is the last resort.
  pick Groq groq/ https://api.groq.com/openai/v1 "$GROQ_API_KEY" "$avail" \
    moonshotai/kimi-k2-instruct-0905 moonshotai/kimi-k2-instruct openai/gpt-oss-120b qwen/qwen3-32b llama-3.3-70b-versatile
else echo "[--]   Groq: GROQ_API_KEY not set"; fi

if [ -n "${BAZAARLINK_API_KEY:-}" ]; then
  # OpenAI-compatible; only models whose id says "free" are considered.
  avail=$(ids "$(api_get https://api.bazaarlink.ai/v1/models "$BAZAARLINK_API_KEY")" | grep -i 'free' || true)
  # shellcheck disable=SC2086
  pick BazaarLink openai/ https://api.bazaarlink.ai/v1 "$BAZAARLINK_API_KEY" "$avail" $avail
else echo "[--]   BazaarLink: BAZAARLINK_API_KEY not set"; fi

echo "Fallback models: $(tr '\n' ' ' < "$out")"
