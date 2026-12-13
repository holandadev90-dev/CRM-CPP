#pragma once

#include "sqlite3.h"
#include <string>
#include <map>
#include <vector>

// ============================================================================
// MÓDULO: ATENDIMENTO, BARBEARIA E CADEIRAS
// ============================================================================

struct ItemComandaLancado
{
    int produto_id;
    std::string nome;
    float preco_unitario;
    int quantidade;
    float subtotal;
};

extern std::map<int, std::vector<ItemComandaLancado>> g_ComandasPorCadeira;

void CadeirasBarber();
void CarregarHistoricoCadeira(sqlite3 *db, int usuarioId, int cadeiraID, int dias);
bool ChecarAgendamentoAtrasado(sqlite3 *db, int barbeiroID);
void RenderizarModalAlertaAtraso();
void RenderizarModalFechamento(sqlite3 *db);

// Modais operacionais de cadeiras e atendimento
void RenderizarModalAdicionarCadeira(sqlite3 *db);
void RenderizarModalEditarCadeira(sqlite3 *db);
void RenderizarModalEncaixeRapido(sqlite3 *db);
void RenderizarModalExcluirCadeira(sqlite3 *db);
void RenderizarModalGerenciarCadeira(sqlite3 *db);
void RenderizarModalAdicionarFoto(sqlite3 *db);

// Controle de estado chamado pelo Core
void FecharModaisBarbearia();
void ResetarSessaoBarbearia();