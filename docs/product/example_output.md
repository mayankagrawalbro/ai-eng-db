# Example Output

This is a representative terminal output from the user-style prompt-example script:

- [prepare_prompt_examples.py](/Users/mayankagrawal/Documents/Balarama/examples/python/prepare_prompt_examples.py)

Command:

```sh
PYTHONPATH=python python3 examples/python/prepare_prompt_examples.py
```

Output:

```text
prompt_example_report

filters
{'language': 'python',
 'split': 'train',
 'has_docstring': True,
 'min_doc_len': 20,
 'max_code_lines': 80}

matching_row_count
2

total_code_length_chars
550

top_repos
[{'value': 'openai/sdk-python', 'count': 1},
 {'value': 'pallets/flask', 'count': 1}]

example_rows
[{'repo': 'openai/sdk-python',
  'path': 'sdk/chat.py',
  'func_name': 'stream_chat',
  'code_line_count': 24,
  'doc_len_chars': 88},
 {'repo': 'pallets/flask',
  'path': 'flask/app.py',
  'func_name': 'route',
  'code_line_count': 30,
  'doc_len_chars': 72}]
```
