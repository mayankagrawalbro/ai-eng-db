import json

import balarama as br


def main() -> None:
    db = br.connect()
    docs = db.create_collection(
        "docs",
        dimension=4,
        metric="cosine",
        metadata_schema={
            "product": br.string,
            "version": br.string,
            "doc_type": br.string,
            "updated_at": br.int64,
        },
    )

    docs.upsert(
        [
            {
                "id": "rotate_keys_v2",
                "vector": [0.98, 0.10, 0.00, 0.00],
                "metadata": {
                    "product": "sdk",
                    "version": "v2",
                    "doc_type": "guide",
                    "updated_at": 20260403,
                },
                "payload": "How to rotate API keys in the v2 SDK.",
            },
            {
                "id": "streaming_python_v2",
                "vector": [0.90, 0.08, 0.02, 0.00],
                "metadata": {
                    "product": "sdk",
                    "version": "v2",
                    "doc_type": "api",
                    "updated_at": 20260320,
                },
                "payload": "How to stream responses in Python with the v2 SDK.",
            },
            {
                "id": "legacy_auth_v1",
                "vector": [0.75, 0.20, 0.05, 0.00],
                "metadata": {
                    "product": "sdk",
                    "version": "v1",
                    "doc_type": "guide",
                    "updated_at": 20250318,
                },
                "payload": "Legacy authentication guide for v1.",
            },
            {
                "id": "billing_overview",
                "vector": [0.05, 0.95, 0.00, 0.00],
                "metadata": {
                    "product": "billing",
                    "version": "v2",
                    "doc_type": "guide",
                    "updated_at": 20260410,
                },
                "payload": "Billing overview and setup.",
            },
        ]
    )

    hits = docs.search(
        query_vector=[1.0, 0.0, 0.0, 0.0],
        top_k=3,
        where={"product": "sdk", "version": "v2"},
    )

    print("docs_demo_results=")
    print(json.dumps(hits, indent=2))


if __name__ == "__main__":
    main()
