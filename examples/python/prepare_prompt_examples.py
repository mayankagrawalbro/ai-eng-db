from __future__ import annotations

import argparse
from pathlib import Path
import pprint

from balarama import CodeCorpusExplorer


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Prepare a small prompt-example report from a code corpus CSV."
    )
    parser.add_argument(
        "--csv",
        type=Path,
        default=Path(__file__).resolve().parents[1] / "data" / "code_corpus_sample.csv",
        help="Path to a code corpus metadata CSV.",
    )
    parser.add_argument("--language", default="python", help="Language to filter.")
    parser.add_argument("--split", default="train", help="Split to filter.")
    parser.add_argument(
        "--min-doc-len",
        type=int,
        default=20,
        help="Minimum docstring length in characters.",
    )
    parser.add_argument(
        "--max-code-lines",
        type=int,
        default=80,
        help="Maximum code line count.",
    )
    parser.add_argument(
        "--limit",
        type=int,
        default=5,
        help="Number of example rows to print.",
    )
    parser.add_argument(
        "--top-n",
        type=int,
        default=5,
        help="Number of top repos to print.",
    )
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    explorer = CodeCorpusExplorer.from_csv(args.csv)

    try:
        common_filters = {
            "language": args.language,
            "split": args.split,
            "has_docstring": True,
            "min_doc_len": args.min_doc_len,
            "max_code_lines": args.max_code_lines,
        }

        print("prompt_example_report")
        print()
        print("filters")
        pprint.pp(common_filters)
        print()

        print("matching_row_count")
        print(explorer.count(**common_filters))
        print()

        print("total_code_length_chars")
        print(explorer.sum_code_length(**common_filters))
        print()

        print("top_repos")
        pprint.pp(explorer.top_repos(top_n=args.top_n, **common_filters))
        print()

        print("example_rows")
        pprint.pp(
            explorer.examples(
                limit=args.limit,
                columns=(
                    "repo",
                    "path",
                    "func_name",
                    "code_line_count",
                    "doc_len_chars",
                ),
                **common_filters,
            )
        )
    finally:
        explorer.close()


if __name__ == "__main__":
    main()
