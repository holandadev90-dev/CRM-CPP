# CRM Multi-Nicho em C++ (Desktop & Mobile Layout)

Sistema de gestão comercial (CRM SaaS Multi-Tenant) desenvolvido em **C++ nativo** com interface gráfica **Dear ImGui**, renderização via **GLFW / OpenGL** e persistência em banco de dados **SQLite**.

Projetado com layout responsivo que se adapta tanto a monitores desktop quanto a janelas estreitas (proporção mobile), garantindo isolamento completo de dados e identidade visual por segmento de negócio.

---

## Principais Funcionalidades

* **Arquitetura Multi-Tenant Segura:** Isolamento estrito por `usuario_id` em todas as consultas SQLite e limpeza completa de estado em memória no logout, impedindo vazamento ou cruzamento de dados entre estabelecimentos.
* **Isolamento Visual e de Temas por Nicho:** Cada área possui sua própria paleta de cores, texturas de fundo e nomenclaturas dinâmicas (ex.: *Barbearia*, *Administração*, *Clínica*, *Salão*, *Lanchonete*).
* **Módulo Barbearia Completo:**
  * Grade responsiva de estações/cadeiras (colunas dinâmicas em desktop e coluna única isolada em proporção mobile).
  * Filtro rápido por profissional/cadeira (`Todas` ou individual).
  * Registro de encaixes, agendamentos sem duplicidade de horário, histórico por ID e foto por estação.
  * Controle de estoque e recebimento via Pix com QR Code configurável por conta.
* **Painel Administrativo Global:** Gestão de estabelecimentos/clientes, criação de novos acessos por nicho, relatórios financeiros e manutenção do sistema.

---

## Estrutura do Projeto

* `main.cpp` — Loop principal da janela, gerenciamento de sessão e roteamento de telas.
* `telas.cpp` / `telas.h` — Tela de login, modais globais (Pix/Fechamento) e catálogo dinâmico de temas por nicho.
* `banco.cpp` / `banco.h` — Inicialização e queries parametrizadas do SQLite.
* `modulo_barbearia.cpp` — Lógica e interface responsiva das cadeiras, agendamentos e histórico da barbearia.
* `modulo_admin.cpp` / `modulo_admin.h` — Central administrativa global.
* `compilar.bat` — Script automatizado de build para Windows (MinGW64).

---

## Pré-requisitos para Compilar e Testar

* **Sistema Operacional:** Windows 10 ou 11 (x64).
* **Compilador:** MinGW-w64 (`g++` com suporte a C++17) configurado no `PATH` do sistema (ex.: `C:\mingw64\bin`).
* **Bibliotecas inclusas no projeto:** Dear ImGui, GLFW, OpenGL (`opengl32`, `gdi32`), `stb_image.h` e SQLite3 (`sqlite3.c`).

---

## Como Baixar, Compilar e Testar

1. **Clone o repositório e entre na pasta do projeto:**
   ```powershell
   git clone [https://github.com/holandadev90-dev/CRM-CPP.git](https://github.com/holandadev90-dev/CRM-CPP.git)
   cd CRM-CPP