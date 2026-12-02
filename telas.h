#pragma once

#include <string>
#include "imgui.h"
#include "sqlite3.h"
#include <GL/gl.h>
#include "modulos.h"
#include "modulo_barbearia.h"

enum TemaCRM
{
    TEMA_DARK_BARBER = 0,
    TEMA_CLASSIC_WOOD,
    TEMA_NEON_CYBER,
    TEMA_LIGHT_MINIMAL
};

// Variáveis globais de fundos e temas (armazenadas na memória em telas.cpp)
extern GLuint texturasFundos[4];
extern int temaFundoAtual;

struct CadeirasContext
{
    // Buffers de Input
    char novoNomeBarbeiro[128] = "";
    char editNomeBarbeiro[128] = "";
    char nomeCliente[128] = "";
    char telefoneCliente[128] = "";
    char obsServico[256] = "";
    char senhaExclusao[64] = "";
    char nomeClienteEncaixe[128] = "";
    char servicoEncaixe[128] = "Corte";
    char caminhoFotoInput[512] = "";

    // Seletores e Valores
    int dataComboIndex = 0;
    int horaIndex = 8;    // 08:00
    int minIndex = 0;     // :00
    int filtroAgenda = 0; // 0 = Hoje, 1 = Próximos 7 Dias, 2 = Todos
    int usuarioLogadoId = 1;
    float valorServico = 40.0f;
    float valorEncaixe = 40.0f;

    // Controle de Cadeiras
    int cadeiraSelecionadaID = -1;
    int cadeiraSelecionadaParaEncaixe = -1;

    // Flags de Modais
    bool modalEncaixe = false;
    bool modalGerenciar = false;
    bool modalEditar = false;
    bool modalExcluir = false;
    bool modalAdicionar = false;
    bool mostrandoHistorico = false;
    bool modalAlertaAtraso = false;
    bool modalFechamento = false;
    bool modalAdicionarFoto = false;

    // Mensagens
    std::string mensagemErroConflito = "";
    std::string erroSenhaExclusao = "";

    // Configuração do Pix
    char chavePixMain[100] = "";     // Ex: "123.456.789-00" ou "contato@barbearia.com"
    char nomeTitularPix[100] = "";   // Ex: "Barbearia do João Ltda"
    bool modalConfigPix = false;     // Controla se o modal de cadastro está aberto
    bool modalReceberPix = false;    // Controla o modal de cobrança/checkout
    float valorCobrancaAtual = 0.0f; // Valor que vai aparecer no QR Code
    char caminhoQrCode[256] = "";
};

extern CadeirasContext ctx;
// ============================================================================
// CORE / GERENCIAMENTO GLOBAL DE TELAS E JANELAS E TEMAS
// ============================================================================

void RenderizarTelaLogin(
    char *loginUsuario, size_t tamUsuario,
    char *loginSenha, size_t tamSenha,
    bool &usuarioLogado,
    std::string &cargoAtual,
    std::string &nomeExibicaoAtual,
    int &usuarioLogadoId,
    std::string &tipoNegocioAtual,
    char *mensagemErro);

void RenderizarTelaPrincipal(bool *p_open, sqlite3 *db, int usuario_id, std::string tipoNegocio);
void AplicarTema(TemaCRM tema);
void RenderizarTituloModal(const char *texto);
bool BotaoSucesso(const char *label, ImVec2 tamanho = ImVec2(0, 0));
bool BotaoCancelar(const char *label, ImVec2 tamanho = ImVec2(0, 0));
void CarregarFundosTemas();
void FecharTodasAsJanelasExclusivas();

// Helpers globais de imagem, texto e data
GLuint CarregarTexturaImagem(const char *filename, int *out_width, int *out_height);
void CopiarImagemParaClipboard(const char *caminhoArquivo);
std::string URLEncode(const std::string &value);
std::string ObterDataAtualTelas();

// ============================================================================
// MÓDULO: GERENCIAMENTO E PAINÉIS ADMINISTRATIVOS
// ============================================================================

void RenderizarJanelaGerenciamento(bool *p_open);
void RenderizarJanelaAvancada(bool *p_open);

// ============================================================================
// MÓDULO: PRODUTOS, ESTOQUE E SERVIÇOS (Reutilizável entre nichos)
// ============================================================================

void desenharJanelaProdutos(bool *p_open, void *db, int usuario_id);
void RenderizarJanelaProdutos(bool *p_open, int usuario_id, std::string tipoNegocio);

// ============================================================================
// MÓDULO: FINANCEIRO E PAGAMENTOS PIX (Reutilizável entre nichos)
// ============================================================================

bool SelecionarImagemQrCode(char *outCaminho, size_t maxTam);
void RenderizarModalConfigPix(sqlite3 *db);
void RenderizarModalReceberPix();
void InicializarDadosPix(sqlite3 *db);