# Testes de host

Cada `tests/*.cpp` vira um executável compilado com o g++ do PC, linkado com `firmware/src/*.cpp` (exceto `main.cpp`). Retorno 0 = passou. Rodar: `make -C firmware test`.

Convenção: sem framework; `assert`-style com mensagem e `return 1`. Um arquivo por módulo (`seguranca.cpp`, `politica.cpp`, `at_parser.cpp`, `sprites.cpp`). Testes que precisam de hardware não entram aqui — vão para os critérios [LAB] da spec.

`tests/dump_steps.cpp` não é teste: `make -C firmware dump-steps` o compila e grava `tests/build/steps.json` (passos de `Spider::build` de todos os `Motion` × apoio 1..3), que `tools/equilibrio.py` lê (simulador estático de equilíbrio; testes em `tools/test_equilibrio.py`: `cd tools && python3 -m unittest`).
