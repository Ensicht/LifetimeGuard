"""Small source-export helpers; strings and preprocessor line boundaries are preserved."""
import re
from pathlib import Path


def strip_comments(text):
    result = []
    i = 0
    raw_literal = re.compile(r'(?:u8|u|U|L)?R"([^\s()\\]{0,16})\(')
    while i < len(text):
        raw = raw_literal.match(text, i)
        if raw:
            end_marker = ')' + raw.group(1) + '"'
            end = text.find(end_marker, raw.end())
            if end < 0:
                raise ValueError("Unclosed C++ raw string")
            end += len(end_marker)
            result.append(text[i:end])
            i = end
        elif text[i] in {'"', "'"}:
            quote, end = text[i], i + 1
            while end < len(text):
                if text[end] == "\\":
                    end += 2
                elif text[end] == quote:
                    end += 1
                    break
                else:
                    end += 1
            result.append(text[i:end])
            i = end
        elif text.startswith("//", i):
            end = text.find("\n", i)
            if end < 0:
                end = len(text)
            # Reject continued line comments rather than silently changing preprocessing.
            if text[i:end].rstrip("\r").endswith("\\"):
                raise ValueError("Continued comment needs explicit review")
            result.append(" ")
            i = end
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            if end < 0:
                raise ValueError("Unclosed C++ comment")
            result.append(" " + "\n" * text[i:end + 2].count("\n"))
            i = end + 2
        else:
            result.append(text[i])
            i += 1
    return "".join(result)


def flatten_fragments(path):
    """Expand assembly fragments, not header guards or third-party headers."""
    text = Path(path).read_text("utf-8")
    return re.sub(r'^#include "([^"\n]+\.inl)"\s*$',
                  lambda m: flatten_fragments(Path(path).parent / m.group(1)), text, flags=re.M)


def enable_stable_cleanup(text):
    """Remove the obsolete opt-out build branch, retaining exactly its enabled code."""
    pattern = r'^#ifdef LG_LOOSE_CLEANUP\n(.*?)^#endif[^\n]*\n'
    def enabled(match):
        body = match.group(1)
        if re.search(r'^\s*#\s*if', body, re.M):
            raise ValueError("Nested cleanup conditional needs review")
        return body.split("#else\n", 1)[0]
    return re.sub(pattern, enabled, text, flags=re.M | re.S)
