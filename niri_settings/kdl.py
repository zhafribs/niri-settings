"""Small KDL subset parser/writer for Niri configuration files."""
from __future__ import annotations

import json
import os
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any


@dataclass
class Node:
    name: str
    args: list[Any] = field(default_factory=list)
    props: dict[str, Any] = field(default_factory=dict)
    children: list["Node"] = field(default_factory=list)
    raw_suffix: str | None = None
    raw_children: str | None = None

    def copy(self) -> "Node":
        return Node(
            self.name,
            list(self.args),
            dict(self.props),
            [c.copy() for c in self.children],
            self.raw_suffix,
            self.raw_children,
        )


@dataclass
class Token:
    kind: str  # WORD, STRING, NL, LBRACE, RBRACE, EQ, SKIP
    value: Any = None


_NUM_INT = re.compile(r"^[+-]?\d+$")
_NUM_FLOAT = re.compile(r"^[+-]?(?:\d+\.\d*|\.\d+|\d+)(?:[eE][+-]?\d+)?$")


def quote(value: str) -> str:
    return json.dumps(value, ensure_ascii=False)


def format_value(value: Any) -> str:
    if value is None:
        return "null"
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, int):
        return str(value)
    if isinstance(value, float):
        if value.is_integer():
            return str(int(value))
        return repr(value)
    if isinstance(value, str):
        return quote(value)
    raise TypeError(f"unsupported KDL value: {value!r}")


def _parse_escaped_string(text: str, start: int) -> tuple[str, int]:
    # start points at opening quote
    out: list[str] = []
    i = start + 1
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"':
            return "".join(out), i + 1
        if c == "\\":
            i += 1
            if i >= n:
                raise ValueError("unterminated escape")
            esc = text[i]
            mapping = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\", '"': '"'}
            if esc in mapping:
                out.append(mapping[esc])
                i += 1
            elif esc == "u" and i + 1 < n and text[i + 1] == "{":
                end = text.find("}", i + 2)
                if end < 0:
                    raise ValueError("bad unicode escape")
                out.append(chr(int(text[i + 2 : end], 16)))
                i = end + 1
            else:
                out.append(esc)
                i += 1
            continue
        out.append(c)
        i += 1
    raise ValueError("unterminated string")


def tokenize(text: str) -> list[Token]:
    tokens: list[Token] = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c in " \t\r":
            i += 1
            continue
        if c in "\n;":
            tokens.append(Token("NL"))
            i += 1
            continue
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            end = text.find("\n", i + 2)
            i = n if end < 0 else end
            continue
        if c == "/" and i + 1 < n and text[i + 1] == "*":
            end = text.find("*/", i + 2)
            if end < 0:
                raise ValueError("unterminated block comment")
            i = end + 2
            continue
        if c == "/" and i + 1 < n and text[i + 1] == "-":
            tokens.append(Token("SKIP"))
            i += 2
            continue
        if c == "{":
            tokens.append(Token("LBRACE"))
            i += 1
            continue
        if c == "}":
            tokens.append(Token("RBRACE"))
            i += 1
            continue
        if c == "=":
            tokens.append(Token("EQ"))
            i += 1
            continue
        if c == '"':
            value, i = _parse_escaped_string(text, i)
            tokens.append(Token("STRING", value))
            continue
        if c == "r":
            j = i + 1
            hashes = 0
            while j < n and text[j] == "#":
                hashes += 1
                j += 1
            if j < n and text[j] == '"':
                end = text.find('"' + "#" * hashes, j + 1)
                if end < 0:
                    raise ValueError("unterminated raw string")
                value = text[j + 1 : end]
                tokens.append(Token("STRING", value))
                i = end + 1 + hashes
                continue
        # bare word
        j = i
        while j < n and text[j] not in " \t\r\n;{}=":
            if text[j] == "/" and j + 1 < n and text[j + 1] in "/*":
                break
            j += 1
        if j == i:
            raise ValueError(f"unexpected character {c!r}")
        tokens.append(Token("WORD", text[i:j]))
        i = j
    return tokens


def _scalar(token: Token) -> Any:
    if token.kind == "STRING":
        return token.value
    if token.kind != "WORD":
        raise ValueError("expected scalar value")
    word = token.value
    if word in ("true", "#true"):
        return True
    if word in ("false", "#false"):
        return False
    if word in ("null", "#null"):
        return None
    if _NUM_INT.match(word):
        return int(word)
    if _NUM_FLOAT.match(word):
        return float(word)
    return word


class Parser:
    def __init__(self, tokens: list[Token]):
        self.tokens = tokens
        self.pos = 0

    def peek(self, offset: int = 0) -> Token | None:
        idx = self.pos + offset
        return self.tokens[idx] if idx < len(self.tokens) else None

    def take(self) -> Token:
        tok = self.peek()
        if tok is None:
            raise ValueError("unexpected end of config")
        self.pos += 1
        return tok

    def skip_separators(self) -> None:
        while self.peek() is not None and self.peek().kind == "NL":
            self.pos += 1

    def parse_nodes(self, stop_on_brace: bool = False) -> list[Node]:
        nodes: list[Node] = []
        while True:
            self.skip_separators()
            tok = self.peek()
            if tok is None:
                if stop_on_brace:
                    raise ValueError("unterminated block")
                return nodes
            if tok.kind == "RBRACE":
                if not stop_on_brace:
                    raise ValueError("unexpected '}'")
                self.pos += 1
                return nodes
            if tok.kind == "SKIP":
                self.pos += 1
                self.skip_separators()
                if self.peek() is not None:
                    self._skip_node()
                continue
            nodes.append(self._parse_node())

    def _skip_node(self) -> None:
        if self.peek() is not None:
            self.take()
        while self.peek() is not None and self.peek().kind not in ("NL", "RBRACE"):
            tok = self.peek()
            if tok.kind == "LBRACE":
                depth = 0
                while self.peek() is not None:
                    t = self.take()
                    if t.kind == "LBRACE":
                        depth += 1
                    elif t.kind == "RBRACE":
                        depth -= 1
                        if depth == 0:
                            break
                break
            self.take()

    def _parse_node(self) -> Node:
        name_tok = self.take()
        if name_tok.kind not in ("WORD", "STRING"):
            raise ValueError("expected node name")
        node = Node(str(name_tok.value))
        while True:
            tok = self.peek()
            if tok is None or tok.kind == "NL" or tok.kind == "RBRACE":
                break
            if tok.kind == "LBRACE":
                self.take()
                node.children = self.parse_nodes(stop_on_brace=True)
                break
            if tok.kind in ("WORD", "STRING"):
                next_tok = self.peek(1)
                if next_tok is not None and next_tok.kind == "EQ":
                    key_tok = self.take()
                    self.take()  # =
                    val_tok = self.take()
                    if val_tok.kind in ("NL", "LBRACE", "RBRACE", "EQ"):
                        raise ValueError("expected property value")
                    node.props[str(key_tok.value)] = _scalar(val_tok)
                    continue
                self.take()
                node.args.append(_scalar(tok))
                continue
            raise ValueError(f"unexpected token {tok.kind} in node {node.name}")
        return node


def parse(text: str) -> list[Node]:
    return Parser(tokenize(text)).parse_nodes()


def serialize_props(props: dict[str, Any]) -> str:
    return " ".join(f"{key}={format_value(value)}" for key, value in props.items())


def serialize_node(node: Node, indent: int = 0, inline: bool = False) -> str:
    pad = "" if inline else "  " * indent
    if node.raw_suffix is not None:
        suffix = node.raw_suffix.strip()
        return f"{pad}{node.name}" + (f" {suffix}" if suffix else "")
    if node.raw_children is not None:
        body = node.raw_children.strip()
        if not body:
            return f"{pad}{node.name} {{}}"
        lines = []
        for line in body.splitlines():
            lines.append(f"{'  ' * (indent + 1)}{line.strip()}")
        return f"{pad}{node.name} {{\n" + "\n".join(lines) + f"\n{pad}}}"
    parts = [node.name]
    for arg in node.args:
        parts.append(format_value(arg))
    for key, value in node.props.items():
        parts.append(f"{key}={format_value(value)}")
    head = " ".join(parts)
    if not node.children:
        return f"{pad}{head}"
    if inline:
        children_inline = " ".join(serialize_node(child, 0, True) + ";" for child in node.children)
        return f"{head} {{ {children_inline} }}"
    lines = [f"{pad}{head} {{"]
    for child in node.children:
        lines.append(serialize_node(child, indent + 1))
    lines.append(f"{pad}}}")
    return "\n".join(lines)


def serialize_nodes(nodes: list[Node]) -> str:
    if not nodes:
        return ""
    return "\n".join(serialize_node(node) for node in nodes) + "\n"


def _expand_path(raw: str, base_dir: Path) -> Path:
    path = Path(os.path.expanduser(raw))
    if not path.is_absolute():
        path = base_dir / path
    return path


def load_with_includes(
    path: Path, _seen: set[Path] | None = None, skip: set[Path] | None = None
) -> list[Node]:
    seen = set() if _seen is None else set(_seen)
    lexical = path
    key = lexical.absolute()
    if key in seen:
        return []
    if skip is not None and key in skip:
        return []
    seen.add(key)
    text = path.read_text(encoding="utf-8")
    nodes = parse(text)
    out: list[Node] = []
    for node in nodes:
        if node.name == "include" and node.args and isinstance(node.args[0], str):
            include_path = _expand_path(node.args[0], path.parent)
            optional = node.props.get("optional") is True
            if not include_path.exists():
                if optional:
                    continue
                raise FileNotFoundError(f"include not found: {include_path}")
            out.extend(load_with_includes(include_path, seen, skip))
            continue
        out.append(node)
    return out


def parse_flat_fragment(text: str) -> list[Node]:
    """Parse KDL provided in a free-form raw editor without failing on blanks."""
    return parse(text) if text.strip() else []
