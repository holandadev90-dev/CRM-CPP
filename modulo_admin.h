#pragma once

#include "sqlite3.h"
#include <string>
#include <vector>
#include "banco.h"

struct ItemBruto
{
    int id;
    std::string estabelecimento;
    std::string categoria;
    std::string cliente;
    std::string descricao;
    double valor;
    std::string data;
    std::string cadeira;
};

struct ComandaAgrupada
{
    int numeroComanda = 0;
    std::string estabelecimento;
    std::string cliente;
    std::string origem;
    std::string unidade = "Balcao / Sem Cadeira";
    std::string dataHora;
    std::vector<std::string> itensDetalhados;
    double totalServicosComanda = 0.0;
    double totalProdutosComanda = 0.0;
    double valorTotalComanda = 0.0;
};

struct ResumoMes
{
    std::string mesAno;
    double servicos = 0.0;
    double produtos = 0.0;
    int qtdComandas = 0;
};

struct ResumoCadeira
{
    std::string nomeCadeira;
    double servicos = 0.0;
    double produtos = 0.0;
    int qtdComandas = 0;
};

struct DadosRelatorioExecutivo
{
    std::string nomeEstabelecimento;
    std::string slugEstabelecimento;
    std::string nomePeriodo;
    std::string slugPeriodo;
    double totalServicos;
    double totalProdutos;
    double faturamentoTotal;
    double ticketMedio;
    bool incluirExtratoCompleto;
    std::vector<ItemFinanceiroBruto> itensBrutos;
    std::vector<ComandaConsolidada> comandas;
    std::vector<ResumoPeriodoMes> resumoMensal;
    std::vector<ResumoUnidadeNegocio> resumoCadeiras;
};
// ============================================================================
// MÓDULO: ADMINISTRAÇÃO DO SISTEMA, USUÁRIOS E RELATÓRIOS
// ============================================================================

void RenderizarPainelAdmin(sqlite3 *db, int usuario_id);

bool exportarRelatorioExecutivoHTML(const DadosRelatorioExecutivo &dados);