# Projeto 2: Cena 3D (opção 1, mesa e objetos)

INF1761 Computação Gráfica, PUC-Rio. Cena 3D em C++ e WebGPU (wgpu-native e GLFW), construída sobre o grafo de cena fornecido em aula.

## Como compilar e rodar

```
cd C++
make projeto2
./projeto2
```

Requer GLFW (`brew install glfw`) e os headers e a biblioteca do wgpu-native em `/opt/homebrew/include` e `/opt/homebrew/lib`.

## O que a cena tem

- Mesa, caixa, folha de papel e esferas instanciadas a partir de um único cubo e uma única esfera, em um grafo de cena.
- Iluminação por fragmento, com uma luz de spot (`SpotLight`, `shaders/proj2/scene.wgsl`).
- Decals: smiley na caixa, mapa-múndi no globo, folha de papel.
- Arcball associado à câmera (arrastar com o mouse).

## Efeitos opcionais (teclado)

| Tecla | Efeito |
| --- | --- |
| F | neblina |
| C | plano de corte (a seção cortada aparece em laranja) |
| L | segunda fonte de luz (pontual, azulada) |
| B | mapa de rugosidade (relevo da Terra e dimples da bola de golfe) |
| Q | sai |

## Arquivos do projeto

- `C++/main_projeto2.cpp`: cena, efeitos e interação.
- `C++/spotlight.h`, `C++/spotlight.cpp`: classe da luz de spot.
- `shaders/proj2/scene.wgsl`: iluminação por fragmento, spot, luz adicional, neblina, plano de corte e rugosidade.
- `C++/texture.cpp`: geração de mipmaps (alteração sobre o código base).

O restante de `C++/`, `shaders/` e `images/` é o código base do grafo de cena fornecido pelo professor.
