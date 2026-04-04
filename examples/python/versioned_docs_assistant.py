import argparse
import json
import math
import re
from typing import Any

import balarama as br


VOCABULARY = [
    "api",
    "async",
    "auth",
    "billing",
    "events",
    "guide",
    "key",
    "keys",
    "legacy",
    "migration",
    "python",
    "realtime",
    "responses",
    "rotate",
    "sdk",
    "stream",
    "streaming",
    "token",
    "version",
    "webhooks",
]

VOCAB_INDEX = {token: index for index, token in enumerate(VOCABULARY)}

DOCUMENTS = [
    {
        "id": "streaming_python_v2",
        "title": "Stream responses in Python",
        "text": "Python SDK v2 API guide for streaming responses and async event handling.",
        "metadata": {
            "product": "sdk",
            "version": "v2",
            "doc_type": "api",
            "language": "python",
            "updated_at": 20260320,
        },
    },
    {
        "id": "rotate_keys_v2",
        "title": "Rotate API keys in Python",
        "text": "Python SDK guide for rotating API keys in the v2 SDK and updating tokens safely.",
        "metadata": {
            "product": "sdk",
            "version": "v2",
            "doc_type": "guide",
            "language": "python",
            "updated_at": 20260403,
        },
    },
    {
        "id": "legacy_auth_v1",
        "title": "Legacy authentication",
        "text": "Older guide for SDK v1 auth token setup and legacy key flows.",
        "metadata": {
            "product": "sdk",
            "version": "v1",
            "doc_type": "guide",
            "language": "python",
            "updated_at": 20250318,
        },
    },
    {
        "id": "billing_webhooks_v2",
        "title": "Billing webhooks overview",
        "text": "Guide to billing webhooks and invoice events for the billing product.",
        "metadata": {
            "product": "billing",
            "version": "v2",
            "doc_type": "guide",
            "language": "python",
            "updated_at": 20260410,
        },
    },
    {
        "id": "realtime_events_v2",
        "title": "Realtime event streaming",
        "text": "Realtime product guide for events, async subscriptions, and streaming connections.",
        "metadata": {
            "product": "realtime",
            "version": "v2",
            "doc_type": "guide",
            "language": "python",
            "updated_at": 20260411,
        },
    },
    {
        "id": "migration_v2",
        "title": "SDK migration checklist",
        "text": "Python SDK migration guide from legacy SDK patterns to version v2 APIs.",
        "metadata": {
            "product": "sdk",
            "version": "v2",
            "doc_type": "guide",
            "language": "python",
            "updated_at": 20260328,
        },
    },
]


def tokenize(text: str) -> list[str]:
    return re.findall(r"[a-z0-9]+", text.lower())


def embed_text(text: str) -> list[float]:
    counts = [0.0] * len(VOCABULARY)
    for token in tokenize(text):
        index = VOCAB_INDEX.get(token)
        if index is not None:
            counts[index] += 1.0

    norm = math.sqrt(sum(value * value for value in counts))
    if norm == 0.0:
        return counts
    return [value / norm for value in counts]


def build_database() -> tuple[br.Database, br.Collection]:
    db = br.connect()
    docs = db.create_collection(
        "help_center",
        dimension=len(VOCABULARY),
        metric="cosine",
        metadata_schema={
            "product": br.string,
            "version": br.string,
            "doc_type": br.string,
            "language": br.string,
            "updated_at": br.int64,
        },
    )
    docs.upsert(
        [
            {
                "id": document["id"],
                "vector": embed_text(f"{document['title']} {document['text']}"),
                "metadata": document["metadata"],
                "payload": f"{document['title']}\n\n{document['text']}",
            }
            for document in DOCUMENTS
        ]
    )
    return db, docs


def build_where(args: argparse.Namespace) -> dict[str, Any] | None:
    where: dict[str, Any] = {}
    if args.product:
        where["product"] = args.product
    if args.version:
        where["version"] = args.version
    if args.doc_type:
        where["doc_type"] = args.doc_type
    if args.language:
        where["language"] = args.language
    return where or None


def run_single_query(collection: br.Collection, args: argparse.Namespace) -> dict[str, Any]:
    where = build_where(args)
    query_vector = embed_text(args.query)
    if not any(query_vector):
        raise SystemExit(
            "query did not match the demo vocabulary; try terms like stream, python, rotate, keys, billing, or migration"
        )
    hits = collection.search(
        query_vector=query_vector,
        top_k=args.top_k,
        where=where,
    )
    return {
        "query": args.query,
        "filters": where or {},
        "stats": collection.stats(),
        "hits": hits,
    }


def run_batch_demo(collection: br.Collection) -> dict[str, Any]:
    queries = [
        "How do I stream responses in the Python SDK?",
        "How do I rotate API keys safely?",
    ]
    where = {"product": "sdk", "version": "v2", "language": "python"}
    results = collection.batch_search(
        query_vectors=[embed_text(query) for query in queries],
        top_k=2,
        where=where,
    )
    return {
        "queries": queries,
        "filters": where,
        "top_ids": [[hit["id"] for hit in query_hits] for query_hits in results],
    }


def print_text_results(result: dict[str, Any]) -> None:
    print("versioned_docs_assistant")
    print(f"query={result['query']}")
    print(f"filters={json.dumps(result['filters'], sort_keys=True)}")
    print(
        "collection="
        f"{result['stats']['name']} "
        f"records={result['stats']['live_count']} "
        f"metric={result['stats']['metric']}"
    )
    for index, hit in enumerate(result["hits"], start=1):
        print(
            f"{index}. id={hit['id']} "
            f"score={hit['score']:.4f} "
            f"product={hit['metadata']['product']} "
            f"version={hit['metadata']['version']} "
            f"doc_type={hit['metadata']['doc_type']}"
        )
        if hit["payload"] is not None:
            first_line = hit["payload"].splitlines()[0]
            print(f"   title={first_line}")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Sample local retrieval program built on the Balarama collection API."
    )
    parser.add_argument(
        "--query",
        default="How do I stream responses in the Python SDK?",
        help="Query text for the demo search.",
    )
    parser.add_argument("--product", default="sdk", help="Optional product filter.")
    parser.add_argument("--version", default="v2", help="Optional version filter.")
    parser.add_argument("--doc-type", default=None, help="Optional doc_type filter.")
    parser.add_argument("--language", default="python", help="Optional language filter.")
    parser.add_argument("--top-k", type=int, default=3, help="Number of hits to return.")
    parser.add_argument("--json", action="store_true", help="Print the result as JSON.")
    parser.add_argument(
        "--batch-demo",
        action="store_true",
        help="Also run a small batch_search demo after the main query.",
    )
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    db, docs = build_database()
    try:
        result = run_single_query(docs, args)
        if args.json:
            print(json.dumps(result, indent=2))
        else:
            print_text_results(result)

        if args.batch_demo:
            batch = run_batch_demo(docs)
            print("batch_demo=")
            print(json.dumps(batch, indent=2))
    finally:
        db.close()


if __name__ == "__main__":
    main()
