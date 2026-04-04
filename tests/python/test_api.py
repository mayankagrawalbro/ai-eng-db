import unittest

import balarama as br


class PythonApiTests(unittest.TestCase):
    def test_create_upsert_get_and_stats(self) -> None:
        db = br.connect()
        docs = db.create_collection(
            "docs",
            dimension=3,
            metric="cosine",
            metadata_schema={
                "product": br.string,
                "updated_at": br.int64,
                "priority": br.float64,
                "featured": br.bool,
            },
        )

        processed = docs.upsert(
            [
                {
                    "id": "doc_1",
                    "vector": [1.0, 0.0, 0.0],
                    "metadata": {
                        "product": "sdk",
                        "updated_at": 20260403,
                        "priority": 0.9,
                        "featured": True,
                    },
                    "payload": "Rotate API keys",
                },
                {
                    "id": "doc_2",
                    "vector": [0.8, 0.2, 0.0],
                    "metadata": {
                        "product": "sdk",
                        "updated_at": 20250318,
                        "priority": 0.2,
                        "featured": False,
                    },
                    "payload": "Legacy auth",
                },
            ]
        )
        self.assertEqual(processed, 2)

        got = docs.get(["doc_1", "missing"])
        self.assertEqual(got[0]["id"], "doc_1")
        self.assertEqual(got[0]["metadata"]["product"], "sdk")
        self.assertIsNone(got[1])

        stats = docs.stats()
        self.assertEqual(stats["record_count"], 2)
        self.assertEqual(stats["live_count"], 2)

    def test_search_and_batch_search(self) -> None:
        db = br.connect()
        docs = db.create_collection(
            "docs",
            dimension=3,
            metric="cosine",
            metadata_schema={
                "product": br.string,
                "updated_at": br.int64,
                "priority": br.float64,
                "featured": br.bool,
            },
        )

        docs.upsert(
            [
                {
                    "id": "doc_a",
                    "vector": [1.0, 0.0, 0.0],
                    "metadata": {
                        "product": "sdk",
                        "updated_at": 20260403,
                        "priority": 0.95,
                        "featured": True,
                    },
                    "payload": "Rotate API keys",
                },
                {
                    "id": "doc_b",
                    "vector": [0.8, 0.2, 0.0],
                    "metadata": {
                        "product": "sdk",
                        "updated_at": 20250318,
                        "priority": 0.25,
                        "featured": False,
                    },
                    "payload": "Legacy auth guide",
                },
                {
                    "id": "doc_c",
                    "vector": [0.0, 1.0, 0.0],
                    "metadata": {
                        "product": "docs",
                        "updated_at": 20260410,
                        "priority": 0.80,
                        "featured": True,
                    },
                    "payload": "Billing guide",
                },
            ]
        )

        hits = docs.search(
            query_vector=[1.0, 0.0, 0.0],
            top_k=2,
            where={"product": "sdk"},
        )
        self.assertEqual([hit["id"] for hit in hits], ["doc_a", "doc_b"])

        filtered = docs.search(
            query_vector=[1.0, 0.0, 0.0],
            top_k=5,
            where={"product": "sdk", "updated_at": {"gte": 20260000}, "featured": True},
        )
        self.assertEqual([hit["id"] for hit in filtered], ["doc_a"])
        self.assertEqual(filtered[0]["payload"], "Rotate API keys")

        payloadless = docs.search(
            query_vector=[1.0, 0.0, 0.0],
            top_k=1,
            where={"product": "sdk"},
            include_payload=False,
        )
        self.assertEqual(payloadless[0]["id"], "doc_a")
        self.assertIsNone(payloadless[0]["payload"])

        batch = docs.batch_search(
            query_vectors=[
                [1.0, 0.0, 0.0],
                [0.0, 1.0, 0.0],
            ],
            top_k=1,
            where={"featured": True},
        )
        self.assertEqual(batch[0][0]["id"], "doc_a")
        self.assertEqual(batch[1][0]["id"], "doc_c")

    def test_delete_counts_existing_ids_only(self) -> None:
        db = br.connect()
        docs = db.create_collection(
            "docs",
            dimension=2,
            metric="dot",
            metadata_schema={
                "product": br.string,
                "updated_at": br.int64,
                "priority": br.float64,
                "featured": br.bool,
            },
        )
        docs.upsert(
            [
                {
                    "id": "x",
                    "vector": [1.0, 0.0],
                    "metadata": {
                        "product": "sdk",
                        "updated_at": 20260403,
                        "priority": 0.5,
                        "featured": True,
                    },
                    "payload": "X",
                }
            ]
        )
        deleted = docs.delete(["missing", "x"])
        self.assertEqual(deleted, 1)
        self.assertEqual(docs.get(["x"]), [None])


if __name__ == "__main__":
    unittest.main()
