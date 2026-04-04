from __future__ import annotations

from pathlib import Path
import unittest

import balarama as br


class HybridTableTests(unittest.TestCase):
    def test_load_rows_and_filter_counts(self) -> None:
        table = br.create_hybrid_table(
            "mini_corpus",
            schema={
                "language": br.text,
                "repo": br.text,
                "doc_len_chars": br.int32,
                "has_docstring": br.int32,
            },
            capacity=4,
        )
        try:
            table.load_rows(
                [
                    {
                        "language": "python",
                        "repo": "repo_b",
                        "doc_len_chars": 72,
                        "has_docstring": 1,
                    },
                    {
                        "language": "go",
                        "repo": "repo_a",
                        "doc_len_chars": 18,
                        "has_docstring": 1,
                    },
                    {
                        "language": "python",
                        "repo": "repo_a",
                        "doc_len_chars": 0,
                        "has_docstring": 0,
                    },
                ]
            )

            self.assertTrue(table.stats()["indexes_ready"])
            self.assertEqual(table.count({"language": "python"}), 2)
            self.assertEqual(
                table.count({"doc_len_chars": {"gte": 10, "lte": 80}, "has_docstring": 1}),
                2,
            )
            self.assertEqual(table.sum("doc_len_chars", {"language": "python"}), 72)
            self.assertEqual(
                table.value_counts("repo", filters={"language": "python"}, top_n=2),
                [
                    {"value": "repo_a", "count": 1},
                    {"value": "repo_b", "count": 1},
                ],
            )
            python_slice = table.where({"language": "python"})
            self.assertEqual(python_slice.count(), 2)
            self.assertEqual(
                python_slice.value_counts("repo", top_n=2),
                [
                    {"value": "repo_a", "count": 1},
                    {"value": "repo_b", "count": 1},
                ],
            )
            self.assertEqual(
                table.rows(filters={"language": "python"}, columns=("repo", "doc_len_chars")),
                [
                    {"repo": "repo_b", "doc_len_chars": 72},
                    {"repo": "repo_a", "doc_len_chars": 0},
                ],
            )
        finally:
            table.close()


class CodeCorpusExplorerTests(unittest.TestCase):
    def test_sample_csv_workflow(self) -> None:
        csv_path = Path(__file__).resolve().parents[2] / "examples" / "data" / "code_corpus_sample.csv"
        explorer = br.CodeCorpusExplorer.from_csv(csv_path)
        try:
            stats = explorer.stats()
            self.assertEqual(stats["row_count"], 12)
            self.assertEqual(explorer.count(language="python", split="test"), 2)
            self.assertEqual(
                explorer.sum_code_length(
                    language="python",
                    split="train",
                    has_docstring=True,
                    min_doc_len=40,
                ),
                550,
            )

            examples = explorer.examples(
                language="python",
                split="test",
                has_docstring=True,
                limit=1,
            )
            self.assertEqual(len(examples), 1)
            self.assertEqual(examples[0]["repo"], "openai/sdk-python")
            self.assertEqual(examples[0]["func_name"], "test_stream")

            self.assertEqual(
                explorer.top_repos(language="python", has_docstring=True, top_n=2),
                [
                    {"value": "openai/sdk-python", "count": 2},
                    {"value": "pallets/flask", "count": 1},
                ],
            )
        finally:
            explorer.close()


if __name__ == "__main__":
    unittest.main()
