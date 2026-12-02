#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

// Define o STB Image com guardas corretas
#ifndef STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#endif

#include "crm_produtos.h"
#include "telas.h"
#include "modulos.h"
#include "imgui.h"
#include "banco.h"
#include "cliente.h"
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

// Mantenha apenas UMA inclusão do stb_image (use o caminho correto do seu projeto)
#include "include/stb_image.h"

static int itemParaExcluirID = -1;
static bool dispararModalExcluirEstoque = false;
static GLuint g_TextureQrCode = 0;
static std::string g_CaminhoAtualCarregado = "";

// ============================================================
// DEFINIÇÃO DAS VARIÁVEIS GLOBAIS DE FUNDOS (Fora de qualquer função)
// ============================================================
GLuint texturasFundos[4] = {0, 0, 0, 0};
int temaFundoAtual = 0;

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

void RenderizarJanelaGerenciamento(bool *p_open)
{
    if (p_open && *p_open)
    {
        ImGui::SetNextWindowSize(ImVec2(800, 500), ImGuiCond_FirstUseEver);

        if (ImGui::Begin("Gerenciamento de Produtos e Servicos", p_open))
        {
            if (ImGui::BeginTabBar("ManagerTabs"))
            {
                if (ImGui::BeginTabItem("Clientes / Nichos"))
                {
                    ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.5f, 1.0f), "Painel de Controle - Estabelecimentos Cadastrados");
                    ImGui::Separator();
                    ImGui::Spacing();

                    std::vector clientes = obterListaClientes();

                    if (clientes.empty())
                    {
                        ImGui::Text("Nenhum cliente cadastrado no sistema no momento.");
                    }
                    else
                    {
                        if (ImGui::BeginTable("TabelaClientesCRM", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
                        {
                            ImGui::TableSetupColumn("ID");
                            ImGui::TableSetupColumn("Usuario");
                            ImGui::TableSetupColumn("Nome de Exibicao");
                            ImGui::TableSetupColumn("Tipo de Negocio");
                            ImGui::TableSetupColumn("Acoes");
                            ImGui::TableHeadersRow();

                            for (const auto &c : clientes)
                            {
                                ImGui::TableNextRow();

                                ImGui::TableSetColumnIndex(0);
                                ImGui::Text("%d", c.id);

                                ImGui::TableSetColumnIndex(1);
                                ImGui::Text("%s", c.username.c_str());

                                ImGui::TableSetColumnIndex(2);
                                ImGui::Text("%s", c.nomeExibicao.c_str());

                                ImGui::TableSetColumnIndex(3);
                                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "%s", c.tipoNegocio.c_str());

                                ImGui::TableSetColumnIndex(4);
                                std::string btnNome = "Editar##" + std::to_string(c.id);
                                if (ImGui::Button(btnNome.c_str()))
                                {
                                    // Ação futura de edição
                                }
                            }
                            ImGui::EndTable();
                        }
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Produtos"))
                {
                    ImGui::Text("Gerencie seus produtos aqui...");
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Servicos"))
                {
                    ImGui::Text("Gerencie seus servicos aqui...");
                    ImGui::EndTabItem();
                }

                ImGui::EndTabBar();
            }
        }
        ImGui::End();
    }
}

void RenderizarJanelaAvancada(bool *p_open)
{
    if (p_open && *p_open)
    {
        ImGui::SetNextWindowSize(ImVec2(700, 450), ImGuiCond_FirstUseEver);

        if (ImGui::Begin("Configuracoes Avancadas e Relatorios", p_open))
        {
            if (ImGui::BeginTabBar("AdvancedTabs"))
            {
                if (ImGui::BeginTabItem("Historico de Clientes"))
                {
                    ImGui::Text("Aqui voce podera puxar o historico detalhado do cliente.");
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Gerenciar / Excluir Clientes"))
                {
                    ImGui::Text("Area para exclusao de clientes por ID ou Nome.");
                    static char buscaCliente[64] = "";
                    ImGui::InputText("ID ou Nome do Cliente", buscaCliente, IM_ARRAYSIZE(buscaCliente));

                    if (ImGui::Button("Excluir Cliente"))
                    {
                        // TODO: Chamar funcao de exclusão do banco
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Relatorios"))
                {
                    ImGui::Text("Geracao de relatorios e metricas do sistema...");
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Reclamacoes / Suporte"))
                {
                    ImGui::Text("Registro e acompanhamento de reclamacoes.");
                    ImGui::EndTabItem();
                }

                ImGui::EndTabBar();
            }
        }
        ImGui::End();
    }
}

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
    ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);

    ImGuiWindowFlags flagsFundo = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.08f, 0.09f, 0.11f, 1.00f));
    if (ImGui::Begin("TelaLoginFundo", nullptr, flagsFundo))
    {
        float larguraCard = 410.0f;
        float alturaCard = 430.0f;

        ImVec2 posCard(
            (viewport->WorkSize.x - larguraCard) * 0.5f,
            (viewport->WorkSize.y - alturaCard) * 0.5f);
        ImGui::SetCursorPos(posCard);

        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(32.0f, 30.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 12.0f));

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.12f, 0.14f, 0.17f, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.18f, 0.55f, 0.45f, 0.70f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.18f, 0.21f, 0.25f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.22f, 0.26f, 0.31f, 1.00f));

        if (ImGui::BeginChild("CardLoginCentral", ImVec2(larguraCard, alturaCard), true, ImGuiWindowFlags_NoScrollbar))
        {
            float larguraInterna = ImGui::GetContentRegionAvail().x;
            float paddingX = ImGui::GetStyle().WindowPadding.x;

            // --- ESPAÇO RESERVADO PARA O NOME DO PROGRAMA ---
            ImGui::Spacing();
            ImGui::SetWindowFontScale(1.60f);
            const char *nomeSistema = "NOME DO SEU CRM"; // <-- Altere aqui quando definir o nome oficial
            float largTitulo = ImGui::CalcTextSize(nomeSistema).x;
            ImGui::SetCursorPosX((larguraInterna - largTitulo) * 0.5f + paddingX);
            ImGui::TextColored(ImVec4(0.25f, 0.80f, 0.60f, 1.0f), "%s", nomeSistema);
            ImGui::SetWindowFontScale(1.0f);

            const char *subtitulo = "Faça seu login para continuar";
            float largSub = ImGui::CalcTextSize(subtitulo).x;
            ImGui::SetCursorPosX((larguraInterna - largSub) * 0.5f + paddingX);
            ImGui::TextDisabled("%s", subtitulo);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // --- CAMPOS DE PREENCHIMENTO ---
            bool apertouEnter = false;

            ImGui::Text("Usuário");
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputTextWithHint("##login_user", "Digite seu usuário", loginUsuario, tamUsuario, ImGuiInputTextFlags_EnterReturnsTrue))
            {
                apertouEnter = true;
            }

            ImGui::Text("Senha");
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputTextWithHint("##login_pass", "Digite sua senha", loginSenha, tamSenha, ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue))
            {
                apertouEnter = true;
            }

            ImGui::Spacing();

            // --- BOTÃO ENTRAR (ACEITA CLIQUE OU TECLA ENTER) ---
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.62f, 0.48f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.72f, 0.56f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.11f, 0.50f, 0.38f, 1.00f));

            if (ImGui::Button("Entrar", ImVec2(-1.0f, 40.0f)) || apertouEnter)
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
                    strcpy(mensagemErro, "");
                }
                else
                {
                    strcpy(mensagemErro, "Usuário ou senha incorretos!");
                }
            }

            ImGui::PopStyleColor(3);

            // --- MENSAGEM DE ERRO CENTRALIZADA ---
            if (strlen(mensagemErro) > 0)
            {
                ImGui::Spacing();
                float largErro = ImGui::CalcTextSize(mensagemErro).x;
                ImGui::SetCursorPosX((larguraInterna - largErro) * 0.5f + paddingX);
                ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", mensagemErro);
            }
        }
        ImGui::EndChild();

        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar(4);
    }
    ImGui::End();
    ImGui::PopStyleColor();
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

    if (ImGui::BeginPopupModal("Configurar Pagamento Pix##ModalPix", &ctx.modalConfigPix, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text("Cadastre a Chave Pix Principal do Estabelecimento:");
        ImGui::Separator();
        ImGui::Spacing();

        // Campos de Texto principais
        ImGui::InputText("Chave Pix (CPF/CNPJ/Email/Tel)", ctx.chavePixMain, sizeof(ctx.chavePixMain));
        ImGui::InputText("Nome do Titular/Empresa", ctx.nomeTitularPix, sizeof(ctx.nomeTitularPix));

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Text("Imagem do QR Code da Barbearia:");
        ImGui::Spacing();

        // Campo editável do caminho (sem a flag ReadOnly para permitir colar ou apagar manualmente)
        ImGui::InputText("##caminhoQrCode", ctx.caminhoQrCode, sizeof(ctx.caminhoQrCode));

        ImGui::SameLine();
        if (ImGui::Button("Buscar..."))
        {
            SelecionarImagemQrCode(ctx.caminhoQrCode, sizeof(ctx.caminhoQrCode));
        }

        ImGui::SameLine();
        // Botão para limpar/apagar o caminho da imagem facilmente
        if (ImGui::Button("Apagar"))
        {
            ctx.caminhoQrCode[0] = '\0';
        }

        // Exibe o caminho atual selecionado ou aviso
        if (strlen(ctx.caminhoQrCode) > 0)
        {
            ImGui::TextColored(ImVec4(0.4f, 0.8f, 0.4f, 1.0f), "Arquivo selecionado: %s", ctx.caminhoQrCode);
        }
        else
        {
            ImGui::TextDisabled("Nenhuma imagem selecionada.");
        }

        ImGui::Spacing();
        ImGui::TextDisabled("Nota: Todos os pagamentos via QR Code das cadeiras\nserão direcionados para esta chave e imagem.");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Button("Salvar Configurações", ImVec2(160, 30)))
        {
            // 1. Grava no banco de dados SQLite
            salvarConfiguracaoPix(db, ctx.usuarioLogadoId, ctx.chavePixMain, ctx.nomeTitularPix, ctx.caminhoQrCode);

            // 2. Recarrega na memóriaRAM para garantir sincronia
            carregarConfiguracaoPix(db, ctx.usuarioLogadoId,
                                    ctx.chavePixMain, sizeof(ctx.chavePixMain),
                                    ctx.nomeTitularPix, sizeof(ctx.nomeTitularPix),
                                    ctx.caminhoQrCode, sizeof(ctx.caminhoQrCode));

            ctx.modalConfigPix = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(100, 30)))
        {
            // Descarta alterações não salvas
            carregarConfiguracaoPix(db, ctx.usuarioLogadoId,
                                    ctx.chavePixMain, sizeof(ctx.chavePixMain),
                                    ctx.nomeTitularPix, sizeof(ctx.nomeTitularPix),
                                    ctx.caminhoQrCode, sizeof(ctx.caminhoQrCode));

            ctx.modalConfigPix = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void RenderizarModalReceberPix()
{
    if (!ctx.modalReceberPix)
        return;

    // 1. Centraliza e fixa o tamanho
    ImGui::SetNextWindowSize(ImVec2(440, 520), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f - 220.0f,
                                   ImGui::GetIO().DisplaySize.y * 0.5f - 260.0f),
                            ImGuiCond_Appearing);

    // 2. Desenha uma camada escura no fundo de toda a tela (Overlay Modal manual)
    ImDrawList *draw_list = ImGui::GetBackgroundDrawList();
    draw_list->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 150));

    // 3. Renderiza a janela sem a flag _NoDocking (usando apenas NoCollapse)
    if (ImGui::Begin("Cobrança e Dados Pix##ModalReceberPix", &ctx.modalReceberPix, ImGuiWindowFlags_NoCollapse))
    {
        // Garante que a janela fique em destaque sobre o fundo
        ImGui::SetWindowFocus();

        ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f), "DADOS PARA PAGAMENTO VIA PIX");
        ImGui::Separator();
        ImGui::Spacing();

        if (strlen(ctx.chavePixMain) > 0)
        {
            ImGui::Text("Chave Pix Cadastrada:");
            ImGui::InputText("##chaveExibicao", ctx.chavePixMain, sizeof(ctx.chavePixMain), ImGuiInputTextFlags_ReadOnly);

            if (strlen(ctx.nomeTitularPix) > 0)
            {
                ImGui::TextDisabled("Titular: %s", ctx.nomeTitularPix);
            }

            ImGui::Spacing();

            // Botão 1: Copiar Chave
            if (ImGui::Button("📋 Copiar Chave Pix", ImVec2(180, 30)))
            {
                ImGui::SetClipboardText(ctx.chavePixMain);
            }

            ImGui::SameLine();

            // Botão 2: Enviar no WhatsApp
            if (ImGui::Button("💬 Enviar no WhatsApp", ImVec2(180, 30)))
            {
                std::string textoMensagem = "💈 *";
                textoMensagem += (strlen(ctx.nomeTitularPix) > 0 ? ctx.nomeTitularPix : "Barbearia");
                textoMensagem += "* 💈\n";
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
                textoMensagem += "Agradecemos a preferência! ✂️✨";

                std::string textoEncoded = URLEncode(textoMensagem);
                std::string url = "https://api.whatsapp.com/send?text=" + textoEncoded;

                ShellExecuteA(NULL, "open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // --- ÁREA DO QR CODE ---
            if (strlen(ctx.caminhoQrCode) > 0)
            {
                if (g_TextureQrCode == 0 && g_CaminhoAtualCarregado != ctx.caminhoQrCode)
                {
                    int width = 0, height = 0;
                    g_TextureQrCode = CarregarTexturaImagem(ctx.caminhoQrCode, &width, &height);
                    g_CaminhoAtualCarregado = ctx.caminhoQrCode;
                }

                if (g_TextureQrCode != 0)
                {
                    ImGui::TextColored(ImVec4(0.3f, 0.7f, 0.9f, 1.0f), "[ QR CODE DA BARBEARIA ]");
                    ImGui::Spacing();

                    ImGui::SetCursorPosX((ImGui::GetWindowSize().x - 200.0f) * 0.5f);
                    ImGui::Image((void *)(intptr_t)g_TextureQrCode, ImVec2(200.0f, 200.0f));

                    ImGui::Spacing();
                    ImGui::TextDisabled("Apresente a tela ao cliente no balcão para leitura.");
                }
                else
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.0f, 1.0f), "Aviso: Imagem do QR Code não pôde ser carregada.");
                }
            }
            else
            {
                ImGui::TextDisabled("Nenhum arquivo de QR Code selecionado.");
            }
        }
        else
        {
            ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Atenção: Nenhuma Chave Pix cadastrada!");
            ImGui::Text("Cadastre uma chave no botão 'Configurar Pix'.");
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Button("Fechar", ImVec2(120, 30)))
        {
            ctx.modalReceberPix = false;
        }
    }
    ImGui::End();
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

void AplicarTema(TemaCRM tema)
{
    temaFundoAtual = (int)tema; // Sincroniza o índice da foto de fundo!

    ImGuiStyle &style = ImGui::GetStyle();
    ImVec4 *colors = style.Colors;

    // --- GEOMETRIA GLOBAL ---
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

    case TEMA_LIGHT_MINIMAL:                                            // --- TEMA CADEIRA (COM MODAIS ESCUROS E LEITURA PERFEITA) ---
        colors[ImGuiCol_WindowBg] = ImVec4(0.14f, 0.16f, 0.20f, 0.92f); // Fundo escuro azulado elegante
        colors[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.14f, 0.18f, 0.96f);  // Modais escuros
        colors[ImGuiCol_ChildBg] = ImVec4(0.09f, 0.10f, 0.13f, 0.60f);  // Cards e subseções

        colors[ImGuiCol_TitleBg] = ImVec4(0.18f, 0.25f, 0.35f, 1.00f);
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.22f, 0.32f, 0.45f, 1.00f);
        colors[ImGuiCol_Header] = ImVec4(0.25f, 0.36f, 0.50f, 0.90f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.32f, 0.45f, 0.60f, 1.00f);

        // Botões padrão do tema (Azul aço nítido)
        colors[ImGuiCol_Button] = ImVec4(0.22f, 0.34f, 0.48f, 0.90f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.30f, 0.44f, 0.60f, 1.00f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.26f, 0.38f, 1.00f);

        // Texto BRANCO para dar leitura total às fontes verdes e amarelas
        colors[ImGuiCol_Text] = ImVec4(0.95f, 0.96f, 0.98f, 1.00f);
        colors[ImGuiCol_TextDisabled] = ImVec4(0.60f, 0.65f, 0.70f, 1.00f);

        // Inputs com fundo escuro sutil
        colors[ImGuiCol_FrameBg] = ImVec4(0.08f, 0.09f, 0.12f, 0.90f);
        colors[ImGuiCol_FrameBgHovered] = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
        colors[ImGuiCol_FrameBgActive] = ImVec4(0.06f, 0.07f, 0.10f, 1.00f);

        // Bordas e Tabelas
        colors[ImGuiCol_Border] = ImVec4(0.30f, 0.40f, 0.50f, 0.50f);
        colors[ImGuiCol_TableHeaderBg] = ImVec4(0.20f, 0.30f, 0.42f, 1.00f);
        colors[ImGuiCol_TableBorderStrong] = ImVec4(0.30f, 0.40f, 0.50f, 0.80f);
        colors[ImGuiCol_TableBorderLight] = ImVec4(0.20f, 0.25f, 0.32f, 0.50f);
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
    int w, h;
    texturasFundos[0] = CarregarTexturaImagem("assets/fundos/fundo_vintage.jpg", &w, &h);
    texturasFundos[1] = CarregarTexturaImagem("assets/fundos/fundo_ferramentas.jpg", &w, &h);
    texturasFundos[2] = CarregarTexturaImagem("assets/fundos/fundo_neon.jpg", &w, &h);
    texturasFundos[3] = CarregarTexturaImagem("assets/fundos/fundo_cadeira.jpg", &w, &h);
}