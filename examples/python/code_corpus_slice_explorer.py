from __future__ import annotations

from pathlib import Path
import pprint

from balarama import CodeCorpusExplorer


def main() -> None:
    csv_path = Path(__file__).resolve().parents[1] / "data" / "code_corpus_sample.csv"
    explorer = CodeCorpusExplorer.from_csv(csv_path)

    try:
        print("code_corpus_stats")
        pprint.pp(explorer.stats())
        print()

        print("python_test_examples_with_docstrings")
        pprint.pp(
            explorer.examples(
                language="python",
                split="test",
                has_docstring=True,
                limit=3,
            )
        )
        print()

        print("sum_code_length_for_docstring_rich_python_train")
        print(
            explorer.sum_code_length(
                language="python",
                split="train",
                has_docstring=True,
                min_doc_len=40,
            )
        )
        print()

        print("top_repos_for_well_documented_examples")
        pprint.pp(
            explorer.top_repos(
                min_doc_len=20,
                has_docstring=True,
                top_n=5,
            )
        )
    finally:
        explorer.close()


if __name__ == "__main__":
    main()
