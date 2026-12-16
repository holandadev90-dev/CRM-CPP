#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define STB_IMAGE_IMPLEMENTATION

#include "crm_produtos.h"
#include "telas.h"
#include "modulos.h"
#include "imgui.h"
#include "banco.h"
#include "cliente.h"
#include "stb_image.h"

#include <queue>
#include <utility>
#include <ctime>
#include <map>
#include <iomanip>
#include <sstream>
#include <vector>
#include <string>
#include <chrono>
#include <iostream>
#include "sqlite3.h"
#include <algorithm>
#include <cctype>
#include <windows.h>
#include <commdlg.h>
#include <cstring>
#include <shellapi.h>

struct DefinicaoTemaNicho
{
    std::string nicho;
    std::string nomeExibido;
    std::string caminhoFoto;
    TemaCRM paletaCores;
    GLuint texturaCarregada;
};

static int itemParaExcluirID = -1;
static bool dispararModalExcluirEstoque = false;
static GLuint g_TextureQrCode = 0;
static std::string g_CaminhoAtualCarregado = "";
static std::vector<DefinicaoTemaNicho> g_CatalogoTemas = {
    // --- TEMAS EXCLUSIVOS DA BARBEARIA ---
    {"Barbearia", "Barber Vintage", "assets/fundos/fundo_vintage.jpg", TEMA_DARK_BARBER, 0},
    {"Barbearia", "Ferramentas", "assets/fundos/fundo_ferramentas.jpg", TEMA_CLASSIC_WOOD, 0},
    {"Barbearia", "Neon Cyber", "assets/fundos/fundo_neon.jpg", TEMA_NEON_CYBER, 0},
    {"Barbearia", "Cadeira Couro", "assets/fundos/fundo_cadeira.jpg", TEMA_LIGHT_MINIMAL, 0},

    // --- TEMAS EXCLUSIVOS DO PAINEL ADMIN / SISTEMA ---
    {"ADMIN", "Executivo Escuro", "", TEMA_CORPORATIVO, 0},
    {"ADMIN", "Azul Aco Administrativo", "", TEMA_LIGHT_MINIMAL, 0},

    // --- EXEMPLOS PRONTOS PARA OS PRÓXIMOS NICHOS (QUANDO ATIVAR) ---
    {"Clinica / Consultorio", "Clinica Clean", "", TEMA_CORPORATIVO, 0},
    {"Salao / Estetica", "Estetica Elegante", "", TEMA_CORPORATIVO, 0},
    {"Lanchonete", "Gastronomia Dark", "", TEMA_CLASSIC_WOOD, 0},
    {"Restaurante", "Bistro Dark", "", TEMA_CLASSIC_WOOD, 0}};

// ============================================================
// DEFINIÇÃO DAS VARIÁVEIS GLOBAIS DE FUNDOS (Fora de qualquer função)
// ============================================================
GLuint texturasFundos[4] = {0, 0, 0, 0};
GLuint g_TexturaFundoAtiva = 0;
int temaFundoAtual = 0;

// Mantém as texturas organizadas por nicho (hoje Barbearia tem 4; fácil expandir depois)
static GLuint texturasBarbearia[4] = {0, 0, 0, 0};
static GLuint texturasCorporativo[4] = {0, 0, 0, 0};

void RenderizarModalExcluirEstoque(sqlite3 *db, int usuario_id);

std::string URLEncode(const std::string &value)
{
    std::ostringstream escaped;
    escaped.fill('0');
    escaped << std::hex;

    for (char c : value)
    {
        if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == '~')
        {
            escaped << c;
        }
        else if (c == ' ')
        {
            escaped << "%20";
        }
        else if (c == '\n')
        {
            escaped << "%0A";
        }
        else
        {
            escaped << '%' << std::setw(2) << (int)(unsigned char)c;
        }
    }
    return escaped.str();
}

struct PixConfig
{
    std::string tipoChave;
    std::string chave;
    std::string nomeTitular;
};

// ==========================================
// 1. ESTRUTURA DE ESTADO DA TELA (CLEAN ARCHITECTURE)
// ==========================================

void FecharTodasAsJanelasExclusivas()
{
    // 1. Reseta a tela de estoque (esta variável existe globalmente)
    extern bool showProdutosWindow;
    showProdutosWindow = false;

    // 2. Modais e janelas do contexto global (Pix, Agendamentos, Edição)
}

// ==========================================
// 3. FUNÇÃO PRINCIPAL DE RENDERIZAÇÃO
// ==========================================

TexturaLogin CarregarTexturaPainelLogin(const char *caminhoArquivo)
{
    TexturaLogin tex;
    int canais = 0;
    unsigned char *dados = stbi_load(caminhoArquivo, &tex.largura, &tex.altura, &canais, 4);
    if (!dados)
    {
        return tex;
    }

    int w = tex.largura;
    int h = tex.altura;
    std::vector<bool> visitado(w * h, false);
    std::queue<std::pair<int, int>> fila;

    auto ehFundoClaro = [&](int x, int y)
    {
        int idx = (y * w + x) * 4;
        return dados[idx + 0] > 235 && dados[idx + 1] > 235 && dados[idx + 2] > 235;
    };

    // Inicia a remoção apenas pelas bordas externas da imagem (nunca entra nas letras internas!)
    for (int x = 0; x < w; ++x)
    {
        if (ehFundoClaro(x, 0))
        {
            fila.push({x, 0});
            visitado[x] = true;
        }
        if (ehFundoClaro(x, h - 1))
        {
            fila.push({x, h - 1});
            visitado[(h - 1) * w + x] = true;
        }
    }
    for (int y = 0; y < h; ++y)
    {
        if (ehFundoClaro(0, y))
        {
            fila.push({0, y});
            visitado[y * w] = true;
        }
        if (ehFundoClaro(w - 1, y))
        {
            fila.push({w - 1, y});
            visitado[y * w + (w - 1)] = true;
        }
    }

    const int dx[4] = {1, -1, 0, 0};
    const int dy[4] = {0, 0, 1, -1};

    while (!fila.empty())
    {
        auto [cx, cy] = fila.front();
        fila.pop();

        // Torna o pixel externo transparente
        dados[(cy * w + cx) * 4 + 3] = 0;

        for (int i = 0; i < 4; ++i)
        {
            int nx = cx + dx[i];
            int ny = cy + dy[i];
            if (nx >= 0 && nx < w && ny >= 0 && ny < h)
            {
                int nIdx = ny * w + nx;
                if (!visitado[nIdx] && ehFundoClaro(nx, ny))
                {
                    visitado[nIdx] = true;
                    fila.push({nx, ny});
                }
            }
        }
    }

    glGenTextures(1, &tex.id);
    glBindTexture(GL_TEXTURE_2D, tex.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, dados);
    stbi_image_free(dados);

    return tex;
}

void RenderizarTelaLogin(
    char *loginUsuario, size_t tamUsuario,
    char *loginSenha, size_t tamSenha,
    bool &usuarioLogado,
    std::string &cargoAtual,
    std::string &nomeExibicaoAtual,
    int &usuarioLogadoId,
    std::string &tipoNegocioAtual,
    char *mensagemErro)
{
    static TexturaLogin texPainel;
    static bool tentouCarregar = false;
    if (!tentouCarregar)
    {
        texPainel = CarregarTexturaPainelLogin("assets/login/login_painel_zn.png");
        tentouCarregar = true;
    }

    ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);

    ImGuiWindowFlags flagsFundo = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                  ImGuiWindowFlags_NoScrollbar;

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.04f, 0.06f, 0.08f, 1.00f));
    if (ImGui::Begin("TelaLoginFundo", nullptr, flagsFundo))
    {
        float menorDimensao = (viewport->WorkSize.x < viewport->WorkSize.y) ? viewport->WorkSize.x : viewport->WorkSize.y;
        float tamanhoPainel = 540.0f;
        if (menorDimensao - 20.0f < tamanhoPainel)
        {
            tamanhoPainel = menorDimensao - 20.0f;
        }
        if (tamanhoPainel < 300.0f)
            tamanhoPainel = 300.0f;

        ImVec2 posPainel(
            (viewport->WorkSize.x - tamanhoPainel) * 0.5f,
            (viewport->WorkSize.y - tamanhoPainel) * 0.5f);

        ImDrawList *drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 pMin(winPos.x + posPainel.x, winPos.y + posPainel.y);
        ImVec2 pMax(pMin.x + tamanhoPainel, pMin.y + tamanhoPainel);

        if (texPainel.id != 0)
        {
            drawList->AddImage((ImTextureID)(intptr_t)texPainel.id, pMin, pMax);
        }
        else
        {
            drawList->AddRectFilled(pMin, pMax, IM_COL32(15, 24, 30, 255), 16.0f);
            drawList->AddRect(pMin, pMax, IM_COL32(0, 230, 180, 255), 16.0f, 0, 2.0f);
        }

        // --- COORDENADAS DOS INPUTS (COBRINDO O PLACEHOLDER ESTÁTICO DA IMAGEM) ---
        float inputX = posPainel.x + tamanhoPainel * 0.240f;
        float inputLargura = tamanhoPainel * (0.812f - 0.240f);
        float inputAltura = tamanhoPainel * 0.044f;

        float userY = posPainel.y + tamanhoPainel * 0.526f;
        float passY = posPainel.y + tamanhoPainel * 0.654f;

        // Cor exata do interior da caixa da imagem para ocultar o texto estático de fundo
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.08f, 0.14f, 0.19f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.10f, 0.17f, 0.23f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.11f, 0.19f, 0.26f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.96f, 0.99f, 1.00f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImVec4(0.50f, 0.58f, 0.65f, 0.90f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, (inputAltura - ImGui::GetFontSize()) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);

        bool apertouEnter = false;

        ImGui::SetCursorPos(ImVec2(inputX, userY));
        ImGui::SetNextItemWidth(inputLargura);
        if (ImGui::InputTextWithHint("##login_user", "Digite seu usuário", loginUsuario, tamUsuario, ImGuiInputTextFlags_EnterReturnsTrue))
        {
            apertouEnter = true;
        }

        ImGui::SetCursorPos(ImVec2(inputX, passY));
        ImGui::SetNextItemWidth(inputLargura);
        if (ImGui::InputTextWithHint("##login_pass", "Digite sua senha", loginSenha, tamSenha, ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue))
        {
            apertouEnter = true;
        }

        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(5);

        // --- BOTÃO ENTRAR ---
        float btnX = posPainel.x + tamanhoPainel * 0.172f;
        float btnY = posPainel.y + tamanhoPainel * 0.742f;
        float btnLargura = tamanhoPainel * (0.828f - 0.172f);
        float btnAltura = tamanhoPainel * 0.075f;

        ImGui::SetCursorPos(ImVec2(btnX, btnY));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.10f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.0f, 0.0f, 0.0f, 0.18f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);

        bool clicouEntrar = ImGui::Button("##btn_entrar_neon", ImVec2(btnLargura, btnAltura));

        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);

        // --- AUTENTICAÇÃO ---
        if (clicouEntrar || apertouEnter)
        {
            std::string cargoTemp = "";
            std::string nomeExibicaoTemp = "";

            if (autenticarUsuarioCompleto(loginUsuario, loginSenha, cargoTemp, nomeExibicaoTemp))
            {
                usuarioLogado = true;
                cargoAtual = cargoTemp;
                nomeExibicaoAtual = nomeExibicaoTemp;
                usuarioLogadoId = obterIdUsuarioPorUsername(loginUsuario);
                tipoNegocioAtual = obterTipoNegocioPorUsername(loginUsuario);

                CarregarTemaNicho(nomeExibicaoAtual, tipoNegocioAtual);
                ctx.usuarioLogadoId = usuarioLogadoId;

                std::string nichoDb, postoDb, profDb;
                obterConfiguracaoNichoUsuario(usuarioLogadoId, nichoDb, postoDb, profDb);
                ctx.nomePosto = postoDb;
                ctx.nomeProfissional = profDb;

                strcpy(mensagemErro, "");
            }
            else
            {
                strcpy(mensagemErro, "Usuário ou senha incorretos!");
            }
        }

        if (strlen(mensagemErro) > 0)
        {
            float erroY = posPainel.y + tamanhoPainel * 0.830f;
            float largErro = ImGui::CalcTextSize(mensagemErro).x;
            ImGui::SetCursorPos(ImVec2(posPainel.x + (tamanhoPainel - largErro) * 0.5f, erroY));
            ImGui::TextColored(ImVec4(1.0f, 0.38f, 0.38f, 1.0f), "%s", mensagemErro);
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
}

void obterConfiguracaoNichoUsuario(int usuarioId, std::string &tipoNegocioRetorno, std::string &nomePostoRetorno, std::string &nomeProfissionalRetorno)
{
    tipoNegocioRetorno = "Geral";
    nomePostoRetorno = "Estacao";
    nomeProfissionalRetorno = "Profissional";

    if (!db || usuarioId <= 0)
        return;

    sqlite3_stmt *stmt = nullptr;
    const char *sql =
        "SELECT COALESCE(NULLIF(TRIM(tipo_negocio), ''), 'Geral'), "
        "       COALESCE(NULLIF(TRIM(nome_posto), ''), 'Estacao'), "
        "       COALESCE(NULLIF(TRIM(nome_profissional), ''), 'Profissional') "
        "FROM usuarios WHERE id = ? LIMIT 1;";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, usuarioId);
        if (sqlite3_step(stmt) == SQLITE_ROW)
        {
            const char *nicho = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
            const char *posto = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
            const char *prof = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2));

            if (nicho)
                tipoNegocioRetorno = nicho;
            if (posto)
                nomePostoRetorno = posto;
            if (prof)
                nomeProfissionalRetorno = prof;
        }
        sqlite3_finalize(stmt);
    }
}
// ==========================================
// FUNÇÕES AUXILIARES PARA PIX //
// ==========================================

void InicializarDadosPix(sqlite3 *db)
{
    carregarConfiguracaoPix(db, ctx.usuarioLogadoId,
                            ctx.chavePixMain, sizeof(ctx.chavePixMain),
                            ctx.nomeTitularPix, sizeof(ctx.nomeTitularPix),
                            ctx.caminhoQrCode, sizeof(ctx.caminhoQrCode));
}

void RenderizarModalConfigPix(sqlite3 *db)
{
    if (ctx.modalConfigPix)
    {
        ImGui::OpenPopup("Configurar Pagamento Pix##ModalPix");
    }

    ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    bool isMobile = (displaySize.x < 600.0f);

    float modalW = isMobile ? (displaySize.x * 0.94f) : 480.0f;
    ImGui::SetNextWindowSize(ImVec2(modalW, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(isMobile ? 14.0f : 18.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);

    if (ImGui::BeginPopupModal("Configurar Pagamento Pix##ModalPix", &ctx.modalConfigPix, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        float availW = ImGui::GetContentRegionAvail().x;
        float btnH = isMobile ? 38.0f : 32.0f;
        float spacing = ImGui::GetStyle().ItemSpacing.x;

        ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "🔑 Chave Pix & QR Code do Estabelecimento");
        ImGui::TextDisabled("Usado automaticamente no fechamento de comandas.");
        ImGui::Spacing();

        // =====================================================================
        // CARD 1: DADOS DA CHAVE PIX
        // =====================================================================
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.15f, 0.18f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::BeginChild("CardDadosChavePix", ImVec2(availW, 132.0f), true, ImGuiWindowFlags_NoScrollbar);
        {
            ImGui::Text("Chave Pix (CPF, CNPJ, E-mail, Celular ou Aleatória):");
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##chavePixInput", "Digite sua chave Pix...", ctx.chavePixMain, sizeof(ctx.chavePixMain));

            ImGui::Spacing();
            ImGui::Text("Nome do Titular ou Estabelecimento:");
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##titularPixInput", "Ex: Barbearia Estilo", ctx.nomeTitularPix, sizeof(ctx.nomeTitularPix));
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImGui::Spacing();

        // =====================================================================
        // CARD 2: IMAGEM DO QR CODE
        // =====================================================================
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.15f, 0.18f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::BeginChild("CardQrCodeConfig", ImVec2(availW, 134.0f), true, ImGuiWindowFlags_NoScrollbar);
        {
            ImGui::Text("🖼️ Imagem do QR Code (Opcional):");
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##caminhoQrCode", "Caminho da imagem PNG/JPG...", ctx.caminhoQrCode, sizeof(ctx.caminhoQrCode));

            ImGui::Spacing();
            float halfW = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.45f, 0.72f, 1.0f));
            if (ImGui::Button("📂 Buscar Imagem", ImVec2(halfW, 32.0f)))
            {
                SelecionarImagemQrCode(ctx.caminhoQrCode, sizeof(ctx.caminhoQrCode));
            }
            ImGui::PopStyleColor();

            ImGui::SameLine();
            if (ImGui::Button("🗑️ Limpar", ImVec2(halfW, 32.0f)))
            {
                ctx.caminhoQrCode[0] = '\0';
            }

            if (strlen(ctx.caminhoQrCode) > 0)
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.45f, 1.0f), "✓ Imagem vinculada");
            else
                ImGui::TextDisabled("Nenhuma imagem selecionada.");
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // =====================================================================
        // RODAPÉ: SALVAR (65%) E CANCELAR (35%)
        // =====================================================================
        float wSalvar = (availW - spacing) * 0.65f;
        float wCancelar = (availW - spacing) * 0.35f;

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.62f, 0.28f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.72f, 0.34f, 1.0f));
        if (ImGui::Button("✅ Salvar Pix", ImVec2(wSalvar, btnH)))
        {
            salvarConfiguracaoPix(db, ctx.usuarioLogadoId, ctx.chavePixMain, ctx.nomeTitularPix, ctx.caminhoQrCode);

            carregarConfiguracaoPix(db, ctx.usuarioLogadoId,
                                    ctx.chavePixMain, sizeof(ctx.chavePixMain),
                                    ctx.nomeTitularPix, sizeof(ctx.nomeTitularPix),
                                    ctx.caminhoQrCode, sizeof(ctx.caminhoQrCode));

            // Força recarregamento da textura caso o usuário tenha trocado a imagem
            g_TextureQrCode = 0;
            g_CaminhoAtualCarregado.clear();

            ctx.modalConfigPix = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.28f, 0.28f, 0.32f, 1.0f));
        if (ImGui::Button("Cancelar", ImVec2(wCancelar, btnH)))
        {
            carregarConfiguracaoPix(db, ctx.usuarioLogadoId,
                                    ctx.chavePixMain, sizeof(ctx.chavePixMain),
                                    ctx.nomeTitularPix, sizeof(ctx.nomeTitularPix),
                                    ctx.caminhoQrCode, sizeof(ctx.caminhoQrCode));

            ctx.modalConfigPix = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();

        ImGui::EndPopup();
    }

    ImGui::PopStyleVar(2);
}

void RenderizarModalReceberPix()
{
    if (!ctx.modalReceberPix)
        return;

    ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    bool isMobile = (displaySize.x < 600.0f);

    float modalW = isMobile ? (displaySize.x * 0.94f) : 440.0f;
    ImGui::SetNextWindowSize(ImVec2(modalW, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    // Camada escura no fundo
    ImDrawList *draw_list = ImGui::GetBackgroundDrawList();
    draw_list->AddRectFilled(ImVec2(0, 0), displaySize, IM_COL32(0, 0, 0, 175));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(isMobile ? 14.0f : 18.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);

    static double tempoCopiado = -10.0;

    if (ImGui::Begin("Receber via Pix##ModalReceberPix", &ctx.modalReceberPix, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        ImGui::SetWindowFocus();
        float availW = ImGui::GetContentRegionAvail().x;
        float btnH = isMobile ? 38.0f : 34.0f;
        float spacing = ImGui::GetStyle().ItemSpacing.x;

        ImGui::TextColored(ImVec4(0.25f, 0.90f, 0.45f, 1.0f), "📱 PAGAMENTO VIA PIX");
        ImGui::Separator();
        ImGui::Spacing();

        if (strlen(ctx.chavePixMain) > 0)
        {
            // Card com a Chave e Ações Rápidas
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.15f, 0.18f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
            float cardChaveH = (strlen(ctx.nomeTitularPix) > 0) ? 128.0f : 108.0f;

            ImGui::BeginChild("CardChaveReceber", ImVec2(availW, cardChaveH), true, ImGuiWindowFlags_NoScrollbar);
            {
                ImGui::TextDisabled("Chave Pix:");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputText("##chaveExibicao", ctx.chavePixMain, sizeof(ctx.chavePixMain), ImGuiInputTextFlags_ReadOnly);

                if (strlen(ctx.nomeTitularPix) > 0)
                {
                    ImGui::TextColored(ImVec4(0.75f, 0.85f, 0.95f, 1.0f), "👤 %s", ctx.nomeTitularPix);
                }

                ImGui::Spacing();

                float halfBtnW = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
                bool recemCopiado = (ImGui::GetTime() - tempoCopiado) < 2.0;

                ImGui::PushStyleColor(ImGuiCol_Button, recemCopiado ? ImVec4(0.15f, 0.65f, 0.30f, 1.0f) : ImVec4(0.20f, 0.48f, 0.75f, 1.0f));
                if (ImGui::Button(recemCopiado ? "✓ Copiada!" : "📋 Copiar Chave", ImVec2(halfBtnW, 34.0f)))
                {
                    ImGui::SetClipboardText(ctx.chavePixMain);
                    tempoCopiado = ImGui::GetTime();
                }
                ImGui::PopStyleColor();

                ImGui::SameLine();

                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.56f, 0.32f, 1.0f));
                if (ImGui::Button("💬 WhatsApp", ImVec2(halfBtnW, 34.0f)))
                {
                    std::string iconeNicho = (ctx.tema.tipoNegocio.find("Barbearia") != std::string::npos) ? "💈" : "✨";
                    std::string nomeCabecalho = (strlen(ctx.nomeTitularPix) > 0)
                                                    ? std::string(ctx.nomeTitularPix)
                                                    : ctx.tema.nomeEstabelecimento;

                    std::string textoMensagem = iconeNicho + " *" + nomeCabecalho + "* " + iconeNicho + "\n";
                    textoMensagem += "___________________________________\n\n";
                    textoMensagem += "Olá! Seguem os dados oficiais para pagamento via *Pix*:\n\n";
                    textoMensagem += "🔑 *Chave Pix:* " + std::string(ctx.chavePixMain) + "\n";

                    if (strlen(ctx.nomeTitularPix) > 0)
                    {
                        textoMensagem += "👤 *Favorecido:* " + std::string(ctx.nomeTitularPix) + "\n";
                    }

                    textoMensagem += "\n📌 *Instruções:*\n";
                    textoMensagem += "1. Copie a chave acima e utilize a opção *Pix Copia e Cola* no seu banco.\n";
                    textoMensagem += "\n___________________________________\n";
                    textoMensagem += "Agradecemos a preferência! ✨";

                    std::string textoEncoded = URLEncode(textoMensagem);
                    std::string url = "https://api.whatsapp.com/send?text=" + textoEncoded;

                    ShellExecuteA(NULL, "open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
                }
                ImGui::PopStyleColor();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            // --- ÁREA DO QR CODE ---
            if (strlen(ctx.caminhoQrCode) > 0)
            {
                if (g_TextureQrCode == 0 && g_CaminhoAtualCarregado != ctx.caminhoQrCode)
                {
                    int width = 0, height = 0;
                    g_TextureQrCode = CarregarTexturaImagem(ctx.caminhoQrCode, &width, &height);
                    g_CaminhoAtualCarregado = ctx.caminhoQrCode;
                }

                ImGui::Spacing();
                if (g_TextureQrCode != 0)
                {
                    float qrSize = isMobile ? (std::min)(190.0f, availW * 0.65f) : 200.0f;

                    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.11f, 0.13f, 0.16f, 1.0f));
                    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
                    ImGui::BeginChild("CardQrExibicao", ImVec2(availW, qrSize + 48.0f), true, ImGuiWindowFlags_NoScrollbar);
                    {
                        float innerW = ImGui::GetContentRegionAvail().x;
                        ImGui::SetCursorPosX((innerW - qrSize) * 0.5f);
                        ImGui::Image((void *)(intptr_t)g_TextureQrCode, ImVec2(qrSize, qrSize));

                        const char *dica = "Aponte a câmera do banco para pagar";
                        float dicaW = ImGui::CalcTextSize(dica).x;
                        if (dicaW < innerW)
                            ImGui::SetCursorPosX((innerW - dicaW) * 0.5f);
                        ImGui::TextDisabled("%s", dica);
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleVar();
                    ImGui::PopStyleColor();
                }
                else
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.2f, 1.0f), "⚠️ Não foi possível carregar a imagem do QR Code.");
                }
            }
        }
        else
        {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.22f, 0.12f, 0.12f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
            ImGui::BeginChild("CardSemPix", ImVec2(availW, 68.0f), true, ImGuiWindowFlags_NoScrollbar);
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "⚠️ Nenhuma Chave Pix cadastrada!");
            ImGui::TextDisabled("Configure sua chave no botão 'Configurar Pix'.");
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.27f, 0.32f, 1.0f));
        if (ImGui::Button("Fechar", ImVec2(-FLT_MIN, btnH)))
        {
            ctx.modalReceberPix = false;
        }
        ImGui::PopStyleColor();
    }
    ImGui::End();

    ImGui::PopStyleVar(2);
}

bool SelecionarImagemQrCode(char *outCaminho, size_t maxTam)
{
    OPENFILENAMEA ofn;
    char szFile[260] = {0};

    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = NULL;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile);
    ofn.lpstrFilter = "Imagens (*.png;*.jpg;*.jpeg)\0*.png;*.jpg;*.jpeg\0Todos os Arquivos (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrFileTitle = NULL;
    ofn.nMaxFileTitle = 0;
    ofn.lpstrInitialDir = NULL;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;

    if (GetOpenFileNameA(&ofn) == TRUE)
    {
        strncpy(outCaminho, ofn.lpstrFile, maxTam - 1);
        return true;
    }
    return false;
}

GLuint CarregarTexturaImagem(const char *filename, int *out_width, int *out_height)
{
    int image_width = 0;
    int image_height = 0;
    unsigned char *image_data = stbi_load(filename, &image_width, &image_height, NULL, 4);
    if (image_data == NULL)
        return 0;

    GLuint image_texture;
    glGenTextures(1, &image_texture);
    glBindTexture(GL_TEXTURE_2D, image_texture);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image_width, image_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image_data);
    stbi_image_free(image_data);

    if (out_width)
        *out_width = image_width;
    if (out_height)
        *out_height = image_height;

    return image_texture;
}

void CopiarImagemParaClipboard(const char *caminhoArquivo)
{
    if (!caminhoArquivo || strlen(caminhoArquivo) == 0)
        return;

    int width = 0, height = 0, channels = 0;
    // Carrega os pixels brutos da imagem via stb_image (RGB - 3 canais)
    unsigned char *imgData = stbi_load(caminhoArquivo, &width, &height, &channels, 3);
    if (!imgData)
        return;

    // Converte os dados RGBA/RGB para o formato Device Independent Bitmap (DIB) do Windows
    int rowSize = ((width * 3 + 3) & ~3); // Alinhamento de 4 bytes por linha no Windows
    DWORD dataSize = rowSize * height;
    DWORD totalSize = sizeof(BITMAPINFOHEADER) + dataSize;

    HGLOBAL hMem = GlobalAlloc(GHND, totalSize);
    if (hMem)
    {
        BYTE *pMem = (BYTE *)GlobalLock(hMem);
        if (pMem)
        {
            BITMAPINFOHEADER *bmi = (BITMAPINFOHEADER *)pMem;
            bmi->biSize = sizeof(BITMAPINFOHEADER);
            bmi->biWidth = width;
            bmi->biHeight = -height; // Inverte para ordem top-down padrão
            bmi->biPlanes = 1;
            bmi->biBitCount = 24;
            bmi->biCompression = BI_RGB;
            bmi->biSizeImage = dataSize;

            BYTE *pPixels = pMem + sizeof(BITMAPINFOHEADER);
            for (int y = 0; y < height; y++)
            {
                BYTE *srcRow = imgData + (y * width * 3);
                BYTE *destRow = pPixels + (y * rowSize);
                for (int x = 0; x < width; x++)
                {
                    // Converte RGB (stb_image) para BGR (Windows Bitmap)
                    destRow[x * 3 + 0] = srcRow[x * 3 + 2]; // B
                    destRow[x * 3 + 1] = srcRow[x * 3 + 1]; // G
                    destRow[x * 3 + 2] = srcRow[x * 3 + 0]; // R
                }
            }
            GlobalUnlock(hMem);

            // Grava o Bitmap na Área de Transferência
            if (OpenClipboard(NULL))
            {
                EmptyClipboard();
                SetClipboardData(CF_DIB, hMem);
                CloseClipboard();
            }
            else
            {
                GlobalFree(hMem);
            }
        }
        else
        {
            GlobalFree(hMem);
        }
    }

    stbi_image_free(imgData);
}

// ==========================================
// 4. FUNÇÃO PRINCIPAL DE RENDERIZAÇÃO DE PRODUTOS SERVIÇOS E ESTOQUE
// ==========================================

void RenderizarModalExcluirEstoque(sqlite3 *db, int usuario_id, int &idParaExcluir)
{
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("ModalConfirmarExclusaoEstoque", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "⚠️ Confirmar Exclusao de Item");
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Text("Deseja realmente remover este produto do seu estoque?");
        ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.0f), "✔ O historico de lucros e vendas registradas sera PRESERVADO.");
        ImGui::Spacing();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.7f, 0.2f, 0.2f, 1.0f));
        if (ImGui::Button("Sim, Excluir do Estoque", ImVec2(180, 30)))
        {

            if (idParaExcluir != -1)
            {
                sqlite3 *dbAtivo = (db != nullptr) ? db : ::db;

                if (dbAtivo)
                {
                    // 1. Desativa no estoque
                    std::string sqlSoft = "UPDATE estoque_barbearia SET ativo = 0 WHERE id = " + std::to_string(idParaExcluir) + ";";
                    sqlite3_exec(dbAtivo, sqlSoft.c_str(), nullptr, nullptr, nullptr);

                    // 2. Apaga o registro
                    std::string sqlDel = "DELETE FROM estoque_barbearia WHERE id = " + std::to_string(idParaExcluir) + ";";
                    sqlite3_exec(dbAtivo, sqlDel.c_str(), nullptr, nullptr, nullptr);

                    // 3. Limpa das comandas abertas na memória
                    for (auto &pair : g_ComandasPorCadeira)
                    {
                        auto &itens = pair.second;
                        for (auto it = itens.begin(); it != itens.end();)
                        {
                            if (it->produto_id == idParaExcluir)
                                it = itens.erase(it);
                            else
                                ++it;
                        }
                    }
                }

                idParaExcluir = -1; // Zera a variável que foi passada por referência (&)
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();

        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(100, 30)))
        {
            idParaExcluir = -1;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

// ==========================================
// BOTÃO DE TEMA DO CRM //
// ==========================================

void CarregarTemaNicho(const std::string &nomeExibicao, const std::string &tipoNegocio)
{
    ctx.tema = TemaNicho(); // Reseta para o padrão
    ctx.tema.nomeEstabelecimento = nomeExibicao.empty() ? "Meu Estabelecimento" : nomeExibicao;
    ctx.tema.tipoNegocio = tipoNegocio.empty() ? "Geral" : tipoNegocio;

    // Adapta automaticamente os textos conforme o tipo_negocio cadastrado
    if (ctx.tema.tipoNegocio.find("Salao") != std::string::npos || ctx.tema.tipoNegocio.find("Beleza") != std::string::npos)
    {
        ctx.tema.termoUnidade = "ESTACAO";
        ctx.tema.termoProfissional = "Especialista";
        ctx.tema.termoBtnAdicionar = "+ Estacao";
        ctx.tema.termoQrCode = "[ QR CODE DO SALAO ]";
    }
    else if (ctx.tema.tipoNegocio.find("Clinica") != std::string::npos || ctx.tema.tipoNegocio.find("Estetica") != std::string::npos)
    {
        ctx.tema.termoUnidade = "SALA";
        ctx.tema.termoProfissional = "Especialista";
        ctx.tema.termoBtnAdicionar = "+ Sala";
        ctx.tema.termoQrCode = "[ QR CODE DA CLINICA ]";
    }
    else if (ctx.tema.tipoNegocio.find("Barbearia") != std::string::npos)
    {
        ctx.tema.termoUnidade = "CADEIRA";
        ctx.tema.termoProfissional = "Barbeiro";
        ctx.tema.termoBtnAdicionar = "+ Cadeira";
        ctx.tema.termoQrCode = "[ QR CODE DA BARBEARIA ]";
    }
    else
    {
        ctx.tema.termoUnidade = "UNIDADE";
        ctx.tema.termoProfissional = "Profissional";
        ctx.tema.termoBtnAdicionar = "+ Profissional";
        ctx.tema.termoQrCode = "[ QR CODE PIX ]";
    }
}

void AplicarTemaPorNicho(const std::string &tipoNegocio, const std::string &cargo, int indiceTema)
{
    std::string chaveNicho = (cargo == "ADMIN") ? "ADMIN" : tipoNegocio;

    // Filtra apenas os temas pertencentes àquela área
    std::vector<const DefinicaoTemaNicho *> temasDaArea;
    for (const auto &item : g_CatalogoTemas)
    {
        if (item.nicho == chaveNicho)
            temasDaArea.push_back(&item);
    }

    if (temasDaArea.empty())
    {
        g_TexturaFundoAtiva = 0;
        AplicarTema(TEMA_CORPORATIVO);
        return;
    }

    int idxSeguro = (indiceTema >= 0 && indiceTema < (int)temasDaArea.size()) ? indiceTema : 0;
    const DefinicaoTemaNicho *selecionado = temasDaArea[idxSeguro];

    AplicarTema(selecionado->paletaCores);
    g_TexturaFundoAtiva = selecionado->texturaCarregada;
}

void AplicarTema(TemaCRM tema)
{
    ImGuiStyle &style = ImGui::GetStyle();
    ImVec4 *colors = style.Colors;

    style.WindowRounding = 6.0f;
    style.ChildRounding = 5.0f;
    style.FrameRounding = 4.0f;
    style.PopupRounding = 6.0f;
    style.FramePadding = ImVec2(8, 4);
    style.ItemSpacing = ImVec2(8, 6);
    style.FrameBorderSize = 1.0f;

    switch (tema)
    {
    case TEMA_DARK_BARBER:
        colors[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.08f, 0.10f, 0.85f);
        colors[ImGuiCol_PopupBg] = ImVec4(0.08f, 0.08f, 0.10f, 0.95f);
        colors[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        colors[ImGuiCol_Header] = ImVec4(0.18f, 0.30f, 0.45f, 0.90f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.24f, 0.38f, 0.55f, 1.00f);
        colors[ImGuiCol_Button] = ImVec4(0.20f, 0.35f, 0.52f, 0.90f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.28f, 0.45f, 0.65f, 1.00f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.15f, 0.28f, 0.42f, 1.00f);
        colors[ImGuiCol_Text] = ImVec4(0.95f, 0.95f, 0.95f, 1.00f);
        colors[ImGuiCol_TextDisabled] = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.16f, 0.20f, 0.90f);
        colors[ImGuiCol_Border] = ImVec4(0.25f, 0.35f, 0.45f, 0.50f);
        colors[ImGuiCol_TableHeaderBg] = ImVec4(0.18f, 0.30f, 0.45f, 1.00f);
        colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.03f);
        break;

    case TEMA_CLASSIC_WOOD:
        colors[ImGuiCol_WindowBg] = ImVec4(0.12f, 0.09f, 0.07f, 0.85f);
        colors[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.09f, 0.07f, 0.95f);
        colors[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        colors[ImGuiCol_Header] = ImVec4(0.35f, 0.22f, 0.15f, 0.90f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.45f, 0.28f, 0.18f, 1.00f);
        colors[ImGuiCol_Button] = ImVec4(0.42f, 0.26f, 0.16f, 0.90f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.55f, 0.34f, 0.20f, 1.00f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.32f, 0.20f, 0.12f, 1.00f);
        colors[ImGuiCol_Text] = ImVec4(0.92f, 0.88f, 0.82f, 1.00f);
        colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.50f, 0.45f, 1.00f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.20f, 0.15f, 0.12f, 0.90f);
        colors[ImGuiCol_Border] = ImVec4(0.45f, 0.30f, 0.20f, 0.50f);
        colors[ImGuiCol_TableHeaderBg] = ImVec4(0.35f, 0.22f, 0.15f, 1.00f);
        colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.03f);
        break;

    case TEMA_NEON_CYBER:
        colors[ImGuiCol_WindowBg] = ImVec4(0.03f, 0.03f, 0.05f, 0.85f);
        colors[ImGuiCol_PopupBg] = ImVec4(0.03f, 0.03f, 0.06f, 0.95f);
        colors[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        colors[ImGuiCol_Header] = ImVec4(0.00f, 0.45f, 0.45f, 0.90f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.00f, 0.60f, 0.55f, 1.00f);
        colors[ImGuiCol_Button] = ImVec4(0.00f, 0.55f, 0.48f, 0.90f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.00f, 0.75f, 0.60f, 1.00f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.00f, 0.42f, 0.36f, 1.00f);
        colors[ImGuiCol_Text] = ImVec4(0.90f, 1.00f, 0.98f, 1.00f);
        colors[ImGuiCol_TextDisabled] = ImVec4(0.30f, 0.60f, 0.55f, 1.00f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.05f, 0.12f, 0.14f, 0.90f);
        colors[ImGuiCol_Border] = ImVec4(0.00f, 0.75f, 0.65f, 0.50f);
        colors[ImGuiCol_TableHeaderBg] = ImVec4(0.00f, 0.45f, 0.45f, 1.00f);
        colors[ImGuiCol_TableRowBgAlt] = ImVec4(0.00f, 1.00f, 0.80f, 0.04f);
        break;

    case TEMA_LIGHT_MINIMAL:
        colors[ImGuiCol_WindowBg] = ImVec4(0.14f, 0.16f, 0.20f, 0.92f);
        colors[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.14f, 0.18f, 0.96f);
        colors[ImGuiCol_ChildBg] = ImVec4(0.09f, 0.10f, 0.13f, 0.60f);
        colors[ImGuiCol_TitleBg] = ImVec4(0.18f, 0.25f, 0.35f, 1.00f);
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.22f, 0.32f, 0.45f, 1.00f);
        colors[ImGuiCol_Header] = ImVec4(0.25f, 0.36f, 0.50f, 0.90f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.32f, 0.45f, 0.60f, 1.00f);
        colors[ImGuiCol_Button] = ImVec4(0.22f, 0.34f, 0.48f, 0.90f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.30f, 0.44f, 0.60f, 1.00f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.26f, 0.38f, 1.00f);
        colors[ImGuiCol_Text] = ImVec4(0.95f, 0.96f, 0.98f, 1.00f);
        colors[ImGuiCol_TextDisabled] = ImVec4(0.60f, 0.65f, 0.70f, 1.00f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.08f, 0.09f, 0.12f, 0.90f);
        colors[ImGuiCol_FrameBgHovered] = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
        colors[ImGuiCol_FrameBgActive] = ImVec4(0.06f, 0.07f, 0.10f, 1.00f);
        colors[ImGuiCol_Border] = ImVec4(0.30f, 0.40f, 0.50f, 0.50f);
        colors[ImGuiCol_TableHeaderBg] = ImVec4(0.20f, 0.30f, 0.42f, 1.00f);
        colors[ImGuiCol_TableBorderStrong] = ImVec4(0.30f, 0.40f, 0.50f, 0.80f);
        colors[ImGuiCol_TableBorderLight] = ImVec4(0.20f, 0.25f, 0.32f, 0.50f);
        colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.03f);
        break;

    case TEMA_CORPORATIVO:
    default:
        g_TexturaFundoAtiva = 0; // Garante que tema corporativo nunca puxa foto de nicho
        colors[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.11f, 0.15f, 0.98f);
        colors[ImGuiCol_PopupBg] = ImVec4(0.11f, 0.13f, 0.18f, 0.98f);
        colors[ImGuiCol_ChildBg] = ImVec4(0.07f, 0.09f, 0.12f, 0.75f);
        colors[ImGuiCol_TitleBg] = ImVec4(0.14f, 0.22f, 0.34f, 1.00f);
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.18f, 0.30f, 0.46f, 1.00f);
        colors[ImGuiCol_Header] = ImVec4(0.20f, 0.34f, 0.52f, 0.90f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.26f, 0.42f, 0.62f, 1.00f);
        colors[ImGuiCol_Button] = ImVec4(0.20f, 0.36f, 0.56f, 0.95f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.28f, 0.46f, 0.68f, 1.00f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.15f, 0.28f, 0.44f, 1.00f);
        colors[ImGuiCol_Text] = ImVec4(0.95f, 0.96f, 0.98f, 1.00f);
        colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.60f, 0.68f, 1.00f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.13f, 0.16f, 0.22f, 0.95f);
        colors[ImGuiCol_Border] = ImVec4(0.25f, 0.35f, 0.48f, 0.55f);
        colors[ImGuiCol_TableHeaderBg] = ImVec4(0.18f, 0.28f, 0.42f, 1.00f);
        colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.03f);
        break;
    }
}

// 1. Título Centralizado com Destaque
void RenderizarTituloModal(const char *texto)
{
    float larguraJanela = ImGui::GetContentRegionAvail().x;
    float larguraTexto = ImGui::CalcTextSize(texto).x;
    ImGui::SetCursorPosX((larguraJanela - larguraTexto) * 0.5f);
    ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "%s", texto);
    ImGui::Spacing();
}

// 2. Botão de Sucesso/Confirmação (Verde elegante adaptável)
bool BotaoSucesso(const char *label, ImVec2 tamanho)
{
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.55f, 0.28f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.68f, 0.35f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.12f, 0.42f, 0.22f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.00f, 1.00f, 1.00f, 1.00f)); // <-- Texto Sempre Branco Nítido

    bool ret = ImGui::Button(label, tamanho);
    ImGui::PopStyleColor(4); // Alterado para 4
    return ret;
}

// 3. Botão Secundário / Cancelar
bool BotaoCancelar(const char *label, ImVec2 tamanho)
{
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.40f, 0.40f, 0.45f, 0.70f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.60f, 0.25f, 0.25f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.18f, 0.18f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.00f, 1.00f, 1.00f, 1.00f)); // <-- Texto Sempre Branco Nítido

    bool ret = ImGui::Button(label, tamanho);
    ImGui::PopStyleColor(4); // Alterado para 4
    return ret;
}

void CarregarFundosTemas()
{
    for (auto &item : g_CatalogoTemas)
    {
        if (!item.caminhoFoto.empty())
        {
            int w = 0, h = 0;
            item.texturaCarregada = CarregarTexturaImagem(item.caminhoFoto.c_str(), &w, &h);
        }
        else
        {
            item.texturaCarregada = 0;
        }
    }
}

void RenderizarSeletorTemaPorNicho(int usuarioId, const std::string &tipoNegocio, const std::string &cargo)
{
    std::string chaveNicho = (cargo == "ADMIN") ? "ADMIN" : tipoNegocio;

    std::vector<const DefinicaoTemaNicho *> temasDaArea;
    for (const auto &item : g_CatalogoTemas)
    {
        if (item.nicho == chaveNicho)
            temasDaArea.push_back(&item);
    }

    ImGui::TextDisabled("Temas (%s):", chaveNicho.c_str());
    ImGui::Separator();

    if (temasDaArea.empty())
    {
        if (ImGui::Selectable("Corporativo Padrao", true))
        {
            AplicarTema(TEMA_CORPORATIVO);
            salvarTemaUsuario(usuarioId, 0);
        }
        return;
    }

    int temaAtualConta = obterTemaUsuario(usuarioId);
    if (temaAtualConta < 0 || temaAtualConta >= (int)temasDaArea.size())
        temaAtualConta = 0;

    for (int i = 0; i < (int)temasDaArea.size(); i++)
    {
        if (ImGui::Selectable(temasDaArea[i]->nomeExibido.c_str(), temaAtualConta == i))
        {
            AplicarTemaPorNicho(tipoNegocio, cargo, i);
            salvarTemaUsuario(usuarioId, i);
        }
    }
}

// =========================================================================
// TABELA CENTRAL DE TEMAS POR ÁREA (PARA ADICIONAR NOVOS TEMAS, BASTA INCLUIR AQUI)
// =========================================================================
