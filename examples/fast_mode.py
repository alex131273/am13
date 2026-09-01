"""Fast mode on the Claude API.

Fast mode runs the same model at up to ~2.5x higher output tokens per second,
at premium pricing ($10 / $50 per MTok on Claude Opus 5 vs. $5 / $25 standard).

Three things are required on every fast-mode request:

  1. the *beta* messages endpoint  -> ``client.beta.messages.*``
  2. the beta flag                 -> ``betas=["fast-mode-2026-02-01"]``
  3. a top-level ``speed`` param   -> ``speed="fast"`` (not a header, not extra_body)

Constraints worth knowing before you turn this on:

  * Research preview, Claude Opus 5 and Opus 4.8 only. ``speed="fast"`` on
    Opus 4.7 returns an error.
  * First-party Claude API (and Managed Agents) only - not Amazon Bedrock,
    Google Vertex AI, or Microsoft Foundry.
  * Not available with the Batch API or Priority Tier.
  * Fast mode draws on its own rate-limit pool, separate from standard Opus.
  * ``speed`` is part of the prompt-cache key, so flipping between fast and
    standard mid-conversation invalidates the cache.
"""

from __future__ import annotations

import os
import time

import anthropic

MODEL = "claude-opus-5"
FAST_BETA = "fast-mode-2026-02-01"

client = anthropic.Anthropic()


# --------------------------------------------------------------------------
# 1. The minimal request
# --------------------------------------------------------------------------
def simple() -> None:
    response = client.beta.messages.create(
        model=MODEL,
        max_tokens=1024,
        speed="fast",
        betas=[FAST_BETA],
        messages=[{"role": "user", "content": "Hello"}],
    )

    # Reports which speed actually served the request: "fast" or "standard".
    print(response.usage.speed)
    print(response.content[0].text)


# --------------------------------------------------------------------------
# 2. Production shape: fall back to standard speed when the fast pool is full
# --------------------------------------------------------------------------
def create_with_fallback(
    *,
    messages: list[anthropic.types.MessageParam],
    max_tokens: int = 16_000,
    retry_once: bool = True,
    **kwargs,
):
    """Try fast mode; on a fast-pool 429, retry once, then drop to standard.

    Fast mode has a dedicated rate limit, so a 429 here does not mean the
    standard Opus pool is exhausted - re-issuing the same request without
    ``speed`` usually succeeds immediately.
    """
    try:
        return client.beta.messages.create(
            model=MODEL,
            max_tokens=max_tokens,
            speed="fast",
            betas=[FAST_BETA],
            messages=messages,
            **kwargs,
        )
    except anthropic.RateLimitError as exc:
        # APIStatusError always carries the response; `retry-after` may be absent.
        retry_after = exc.response.headers.get("retry-after")
        if retry_once and retry_after:
            time.sleep(min(float(retry_after), 60.0))
            try:
                return client.beta.messages.create(
                    model=MODEL,
                    max_tokens=max_tokens,
                    speed="fast",
                    betas=[FAST_BETA],
                    messages=messages,
                    **kwargs,
                )
            except anthropic.RateLimitError:
                pass

        # Same model, standard speed. Note this is a different cache namespace
        # than the fast-mode request above.
        return client.messages.create(
            model=MODEL,
            max_tokens=max_tokens,
            messages=messages,
            **kwargs,
        )


# --------------------------------------------------------------------------
# 3. Streaming - use this for anything with a long or open-ended output
# --------------------------------------------------------------------------
def streamed() -> None:
    with client.beta.messages.stream(
        model=MODEL,
        max_tokens=64_000,
        speed="fast",
        betas=[FAST_BETA],
        thinking={"type": "adaptive", "display": "summarized"},
        messages=[{"role": "user", "content": "Explain B-trees, with examples."}],
    ) as stream:
        for text in stream.text_stream:
            print(text, end="", flush=True)
        final = stream.get_final_message()

    print()
    print(f"speed={final.usage.speed} output_tokens={final.usage.output_tokens}")


if __name__ == "__main__":
    if not (os.environ.get("ANTHROPIC_API_KEY") or os.environ.get("ANTHROPIC_AUTH_TOKEN")):
        print("No API key in the environment; relying on an `ant auth login` profile.")

    simple()

    message = create_with_fallback(
        messages=[{"role": "user", "content": "Summarize the CAP theorem in three sentences."}],
        max_tokens=512,
    )
    print(f"served at: {message.usage.speed}")

    streamed()
