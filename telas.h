#pragma once

#include <string>
#include "imgui.h"
#include "sqlite3.h"
#include <GL/gl.h>
#include "modulos.h"
#include "modulo_barbearia.h"
#include "modulo_admin.h"

enum TemaCRM
{
    TEMA_DARK_BARBER = 0,
    TEMA_CLASSIC_WOOD = 1,
    TEMA_NEON_CYBER = 2,
    TEMA_LIGHT_MINIMAL = 3,
    TEMA_CORPORATIVO = 4 // Visual limpo para Login, Admin e nichos sem foto de barbearia
};

// Variáveis globais de fundos e temas (armazenadas na memória em telas.cpp)
extern GLuint texturasFundos[4];
extern int temaFundoAtual;

struct TemaNicho
{
    std::string nomeEstabelecimento = "Meu Estabelecimento";
    std::string tipoNegocio = "Geral";
    std::string termoUnidade = "CADEIRA";           // Ou "ESTACAO", "SALA", "BOX"
    std::string termoProfissional = "Profissional"; // Em vez de "Barbeiro"
    std::string termoBtnAdicionar = "+ Cadeira";
    std::string termoQrCode = "[ QR CODE DE PAGAMENTO ]";
};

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
    int usuarioLogadoId = 0;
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
    std::string nomePosto = "Estacao";
    std::string nomeProfissional = "Profissional";

    // Configuração do Pix
    char chavePixMain[100] = "";     // Ex: "123.456.789-00" ou "contato@barbearia.com"
    char nomeTitularPix[100] = "";   // Ex: "Barbearia do João Ltda"
    bool modalConfigPix = false;     // Controla se o modal de cadastro está aberto
    bool modalReceberPix = false;    // Controla o modal de cobrança/checkout
    float valorCobrancaAtual = 0.0f; // Valor que vai aparecer no QR Code
    char caminhoQrCode[256] = "";
    TemaNicho tema;
};
GLuint CarregarTexturaImagem(const char *filename, int *out_width, int *out_height);
extern CadeirasContext ctx;

// ============================================================================
// CORE / GERENCIAMENTO GLOBAL DE TELAS E JANELAS E TEMAS
// ============================================================================

struct TexturaLogin
{
    unsigned int id = 0;
    int largura = 0;
    int altura = 0;
};

TexturaLogin CarregarTexturaPainelLogin(const char *caminhoArquivo);

void RenderizarTelaLogin(
    char *loginUsuario, size_t tamUsuario,
    char *loginSenha, size_t tamSenha,
    bool &usuarioLogado,
    std::string &cargoAtual,
    std::string &nomeExibicaoAtual,
    int &usuarioLogadoId,
    std::string &tipoNegocioAtual,
    char *mensagemErro);

void obterConfiguracaoNichoUsuario(int usuarioId, std::string &tipoNegocioRetorno, std::string &nomePostoRetorno, std::string &nomeProfissionalRetorno);
void CarregarTemaNicho(const std::string &nomeExibicao, const std::string &tipoNegocio);
void RenderizarTelaPrincipal(bool *p_open, sqlite3 *db, int usuario_id, std::string tipoNegocio);
void AplicarTema(TemaCRM tema);
void RenderizarTituloModal(const char *texto);
bool BotaoSucesso(const char *label, ImVec2 tamanho = ImVec2(0, 0));
bool BotaoCancelar(const char *label, ImVec2 tamanho = ImVec2(0, 0));
void CarregarFundosTemas();
void FecharTodasAsJanelasExclusivas();
void AplicarTemaPorNicho(const std::string &tipoNegocio, const std::string &cargo, int indiceTema);
void RenderizarSeletorTemaPorNicho(int usuarioId, const std::string &tipoNegocio, const std::string &cargo);

// Helpers globais de imagem, texto e data
extern GLuint g_TexturaFundoAtiva;
void CopiarImagemParaClipboard(const char *caminhoArquivo);
std::string URLEncode(const std::string &value);
std::string ObterDataAtualTelas();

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