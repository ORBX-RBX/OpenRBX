"""Profanity filter for Ventus Portal Safe Chat Mode."""

import re

# Korean and English profanity words (masked with '*' of matching character length)
_KO_WORDS = [
    "개새끼", "씨발", "시발", "씨팔", "시팔", "씹새끼", "씹새", "병신", "븅신",
    "지랄", "존나", "졸라", "새끼", "미친놈", "미친년", "개년", "개놈", "창녀",
    "걸레", "느금마", "느금", "니애미", "애미", "애비", "좆까", "좆같", "좆",
    "보지", "자지", "꺼져", "닥쳐", "엿먹어", "ㅅㅂ", "ㅆㅂ", "ㅂㅅ", "ㅈㄹ", "ㅄ",
]

_EN_WORDS = [
    "motherfucker", "motherfucking", "fuck", "fucker", "fucking", "fucked",
    "shit", "shitty", "bullshit", "bitch", "bitches", "asshole", "bastard",
    "cunt", "dick", "pussy", "slut", "whore", "nigger", "nigga", "faggot",
    "retard", "retarded", "kys",
]

_KO_PATTERN = re.compile("|".join(re.escape(w) for w in sorted(_KO_WORDS, key=len, reverse=True)))
_EN_PATTERN = re.compile(
    r"\b(?:" + "|".join(re.escape(w) for w in sorted(_EN_WORDS, key=len, reverse=True)) + r")\b",
    re.IGNORECASE,
)


def censor_profanity(text: str) -> str:
    """Replace profanity with '*' characters of equal length."""
    if not text:
        return text
    out = _KO_PATTERN.sub(lambda m: "*" * len(m.group(0)), text)
    out = _EN_PATTERN.sub(lambda m: "*" * len(m.group(0)), out)
    return out
