# Python Examples

This directory holds end-to-end Python examples.

Current recommended example:

- `code_corpus_slice_explorer.py`: the main hybrid load-once sample for the code-corpus use case
- `prepare_prompt_examples.py`: a more user-style script for prompt/example selection from a code corpus CSV

Experimental vector-path examples:

- `versioned_docs_assistant.py`
- `docs_demo.py`

Run the code-corpus sample with:

```sh
make demo-code-corpus
```

Run the user-style prompt-example script with:

```sh
PYTHONPATH=python python3 examples/python/prepare_prompt_examples.py
```

Run the older vector sample with:

```sh
make demo-python
```
