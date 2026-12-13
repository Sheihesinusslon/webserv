# webserv // handshake: defence quiz

Open `quiz/index.html` in a browser. No server, no build, no dependencies.

Two modes. **Basic** covers the parts, what each one owns, the rules and the gotchas.
**Advanced** covers the code: classes, their main methods, and the contracts between
modules. Each game draws 10 random questions per block (CONFIG, NET, HTTP, CGI,
GENERAL). A wrong answer shows a hint and the question comes back later in the block.
"give up" shows the answer with its explanation and counts the question as passed
(it is not counted as right first try). A block is linked when all 10 are answered.
Progress is saved in `localStorage`.

## Adding questions

One file per block in `questions/`. Every question has `mode` (`basic` / `advanced`),
`type`, `q`, `hint` (shown on a wrong answer, should not give the answer away) and
`explain` (shown on a right answer). Optional `code` adds a snippet under the question.
In any text, `` `x` `` renders as code and `**x**` as bold.

Ask about how the server works and why, never about the state of the project (what is
done or still to do): those questions go stale. Give enough context in the question
itself to say where in the server it happens.

| type | fields | answer |
|---|---|---|
| `single` | `options` | `answer`: index of the right option |
| `odd` | `options` (statements) | `answer`: index of the FALSE one |
| `multi` | `options` | `answer`: array of indexes |
| `match` | `pairs`: `[[left, right], ...]`, optional `left` / `right` column titles | implicit. Right-hand texts may repeat |
| `order` | `items` in the correct order | implicit |

Options are shuffled on every showing, so write them in any order. If a mode has fewer
than 10 questions in a block, the block is topped up from the other mode.

Changing a question's text, type or options changes its id. A saved game that uses it
is dropped and a new game starts.
