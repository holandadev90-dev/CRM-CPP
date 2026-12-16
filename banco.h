#ifndef BANCO_H
#define BANCO_H

#include <string>
#include <vector>
#include "sqlite3.h"

// ============================================================================
// CONEXÃO GLOBAL E ESTRUTURAS DE DADOS (MODELOS)
// ============================================================================

// Mantido extern apenas para compatibilidade com módulos antigos.
// Nas telas novas, não use 'db' diretamente — chame apenas as funções abaixo.
extern sqlite3 *db;

struct DadosClienteCRM
{
    int id = 0;
    std::string username;
    std::string tipo;
    std::string nomeExibicao;
    std::string tipoNegocio;
    std::string nomePosto = "Estacao";
    std::string nomeProfissional = "Profissional";
    std::string dataCadastro = "";
    std::string dataVencimento = "";
};

struct ItemFinanceiroBruto
{
    int id = 0;
    std::string estabelecimento;
    std::string categoria; // "Servico" ou "Produto"
    std::string cliente;
    std::string descricao;
    double valor = 0.0;
    std::string data;
    std::string unidade; // Nome da cadeira/mesa ou "Balcao / Avulso"
};

struct ComandaConsolidada
{
    int numeroComanda = 0;
    std::string estabelecimento;
    std::string dataHora;
    std::string cliente;
    std::string unidade;
    std::string origem;
    std::vector<std::string> itensDetalhados;
    double totalServicos = 0.0;
    double totalProdutos = 0.0;
    double valorTotal = 0.0;
};

struct ResumoPeriodoMes
{
    std::string mesAno;
    double servicos = 0.0;
    double produtos = 0.0;
    int qtdComandas = 0;
};

struct ResumoUnidadeNegocio
{
    std::string nomeUnidade;
    double servicos = 0.0;
    double produtos = 0.0;
    int qtdComandas = 0;
};

struct ResultadoFinanceiroConsolidado
{
    double totalServicos = 0.0;
    double totalProdutos = 0.0;
    double faturamentoTotal = 0.0;
    double ticketMedio = 0.0;
    int totalComandas = 0;

    std::vector<ItemFinanceiroBruto> itensBrutos;
    std::vector<ComandaConsolidada> comandas;
    std::vector<ResumoPeriodoMes> resumoMensal;
    std::vector<ResumoUnidadeNegocio> resumoUnidades;
};

// ============================================================================
// CORE / INICIALIZAÇÃO, ENCERRAMENTO E UTILITÁRIOS
// ============================================================================

void inicializarBanco();
void fecharBanco(); // Consolida o arquivo WAL e fecha a conexão com segurança
std::string ObterDataeHora();

// ============================================================================
// MÓDULO: AUTENTICAÇÃO E USUÁRIOS (SISTEMA MULTI-USUÁRIO)
// ============================================================================

bool autenticarUsuarioCompleto(std::string username, std::string senha, std::string &cargoRetorno, std::string &nomeExibicaoRetorno);
bool cadastrarNovoUsuario(std::string usuario, std::string senha, std::string tipo,
                          std::string nomeExibicao, std::string tipoNegocio, std::string cpf,
                          std::string nomePosto = "Estacao", std::string nomeProfissional = "Profissional");
int obterIdUsuarioPorUsername(const std::string &username);
std::string obterTipoNegocioPorUsername(const std::string &username);
// Retorna dias restantes para vencer (negativo se vencido, 9999 se sem data) e atualiza status se venceu
int verificarVencimentoConta(int usuarioId, std::string &statusAtualizado, std::string &motivoAtualizado);

// ============================================================================
// MÓDULO: FINANCEIRO E RELATÓRIOS
// ============================================================================

// Versão LIMPA (use esta nas telas novas, sem passar dbConn):
// usuarioId: -1 para todos (Admin), ou ID da conta específica
// periodoIdx: 0 = Hoje, 1 = Mes Atual, 2 = Ano Atual, 3 = Todo o Historico
// unidadeId: -1 para todas, 0 para Balcao/Avulso, >0 para cadeira/mesa específica
ResultadoFinanceiroConsolidado consultarFinanceiroConsolidado(
    int usuarioId,
    int periodoIdx,
    int unidadeId = -1,
    const std::string &rotuloSemUnidade = "Balcao / Avulso");

// ============================================================================
// MÓDULO: CONFIGURAÇÕES E PREFERÊNCIAS (PIX / TEMAS / NICHOS)
// ============================================================================

void salvarConfiguracaoPix(int usuarioId, const std::string &chavePix, const std::string &nomeTitular, const std::string &caminhoQrCode);
void carregarConfiguracaoPix(int usuarioId, char *outChave, size_t sizeChave, char *outTitular, size_t sizeTitular, char *outCaminhoQr, size_t sizeCaminhoQr);
// Controle de bloqueio / pausa de assinatura da conta
bool alterarStatusContaUsuario(int usuarioId, const std::string &novoStatus, const std::string &motivo, const std::string &dataVencimento = "");
std::string obterStatusContaUsuario(int usuarioId, std::string *motivoOut = nullptr);

void salvarTemaUsuario(int usuarioId, int temaId);
int obterTemaUsuario(int usuarioId);

// ============================================================================
// MÓDULO: CLIENTES E ATENDIMENTO
// ============================================================================

std::vector<DadosClienteCRM> obterListaClientes();

// ============================================================================
// MÓDULO: BARBEARIA / AGENDAMENTOS / POSTOS DE ATENDIMENTO
// ============================================================================

void alternarStatusAtendimento(int barbeiroId);
std::string buscarProximoAgendamento(int barbeiroId, const std::string &dataHoje);

// ============================================================================
// MÓDULO: PRODUTOS, ESTOQUE E VENDAS
// ============================================================================

bool inserirProdutoBanco(int usuario_id, const char *nome, float custo, float venda, int estoque);

// ============================================================================
// COMPATIBILIDADE LEGADA (NÃO USAR EM TELAS NOVAS)
// Mantido apenas para o código antigo continuar compilando sem alterações.
// No banco.cpp, cada função abaixo apenas repassa a chamada para a versão limpa acima.
// ============================================================================

ResultadoFinanceiroConsolidado consultarFinanceiroConsolidado(
    sqlite3 *dbConn,
    int usuarioId,
    int periodoIdx,
    int unidadeId = -1,
    const std::string &rotuloSemUnidade = "Balcao / Avulso");

void salvarConfiguracaoPix(sqlite3 *db, int usuarioId, const std::string &chavePix, const std::string &nomeTitular, const std::string &caminhoQrCode);
void carregarConfiguracaoPix(sqlite3 *db, int usuarioId, char *outChave, size_t sizeChave, char *outTitular, size_t sizeTitular, char *outCaminhoQr, size_t sizeCaminhoQr);
void fecharBanco();
void alternarStatusAtendimento(sqlite3 *db, int barbeiroId);
std::string buscarProximoAgendamento(sqlite3 *db, int barbeiroId, const std::string &dataHoje);

void garantirColunaStatusAtendimento(sqlite3 *db);
void garantirColunaUsuarioId(sqlite3 *db, const std::string &tabela);

#endif // BANCO_H