#include <iostream>
#include <string>
#include <cstring>
#include <algorithm>
#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>
#include "banco.h"
#include "telas.h"
#include "modulos.h"
#include "gerenciadorFinanceiro.h"

using namespace std;

std::vector<Cadeira> minhasCadeiras = {
    {1, "Barbeiro Carlos", false, 0.0f, 0, {}},
    {2, "Barbeiro João", false, 0.0f, 0, {}},
    {3, "Barbeiro Pedro", false, 0.0f, 0, {}}};

// Variáveis globais de controle
bool usuarioLogado = false;
bool showProdutosWindow = false;
GerenciadorFinanceiro gerenciadorFinanceiro;
bool abrir_modal_usuario = false;
static bool showAdvancedWindow = false;
static bool showManagerWindow = false;
static bool showClientesWindow = false;
static bool showFinanceiroWindow = false;
static bool exibirModalFechamento = false;
static char nomeExibicao[64] = "";
static int cadeiraSelecionadaIndex = -1;

std::string cargoAtual = "";
std::string nomeExibicaoAtual = "";
std::string tipoNegocioAtual = "";
std::string statusContaAtual = "ATIVO";
std::string motivoBloqueioAtual = "";
int usuarioLogadoId = -1;
int diasParaVencerAtual = 9999; // Inicializado como 9999 para indicar que não há data de vencimento definida

char loginUsuario[64] = "";
char loginSenha[64] = "";
char mensagemErro[128] = "";

int main()
{
    inicializarBanco();

    // CARREGAR DADOS DO PIX LOGO APÓS ABRIR O BANCO
    InicializarDadosPix(db);

    // Inicializa o GLFW
    if (!glfwInit())
        return -1;

    GLFWwindow *window = glfwCreateWindow(1280, 720, "CRM - Sistema de Clientes", NULL, NULL);
    if (!window)
    {
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1); // Ativa o V-Sync

    // Inicialização do ImGui
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    (void)io;
    ImGui::StyleColorsDark();

    // Fonte principal para textos e acentos
    io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f);

    // Mescla a fonte de emojis do Windows na mesma fonte (carrega todos os ícones sob demanda)
    ImFontConfig config;
    config.MergeMode = true;
    config.PixelSnapH = true;

    io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\seguiemj.ttf", 16.0f, &config);

    // Inicializa os backends (o próprio OpenGL3 constrói a fonte automaticamente agora)
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");

    // Agora o contexto OpenGL está pronto para carregar as fotos dos temas
    CarregarFundosTemas();
    AplicarTema(TEMA_DARK_BARBER);

    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // Renderização das janelas principais do ImGui
        if (!usuarioLogado)
        {
            RenderizarTelaLogin(
                loginUsuario, sizeof(loginUsuario),
                loginSenha, sizeof(loginSenha),
                usuarioLogado,
                cargoAtual,
                nomeExibicaoAtual,
                usuarioLogadoId,
                tipoNegocioAtual,
                mensagemErro);

            // Assim que o usuario acabar de logar, vincula o ID, verifica vencimento e restaura o tema
            if (usuarioLogado)
            {
                ctx.usuarioLogadoId = usuarioLogadoId;
                if (cargoAtual != "ADMIN")
                {
                    diasParaVencerAtual = verificarVencimentoConta(usuarioLogadoId, statusContaAtual, motivoBloqueioAtual);
                }
                else
                {
                    statusContaAtual = "ATIVO";
                    motivoBloqueioAtual = "";
                    diasParaVencerAtual = 9999;
                }
                InicializarDadosPix(db);
                AplicarTemaPorNicho(tipoNegocioAtual, cargoAtual, obterTemaUsuario(usuarioLogadoId));
            }
        }
        else if (cargoAtual != "ADMIN" && statusContaAtual != "ATIVO")
        {
            const ImGuiViewport *viewport = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(viewport->WorkPos);
            ImGui::SetNextWindowSize(viewport->WorkSize);

            ImGuiWindowFlags flagsBloqueio = ImGuiWindowFlags_NoCollapse |
                                             ImGuiWindowFlags_NoResize |
                                             ImGuiWindowFlags_NoMove |
                                             ImGuiWindowFlags_NoTitleBar;

            ImGui::Begin("##TelaContaSuspensa", NULL, flagsBloqueio);

            ImVec2 areaTotal = ImGui::GetContentRegionAvail();
            float larguraCard = (areaTotal.x < 500.0f) ? (areaTotal.x - 24.0f) : 460.0f;
            float alturaCard = 290.0f;

            float offsetX = (areaTotal.x - larguraCard) * 0.5f;
            float offsetY = (areaTotal.y - alturaCard) * 0.45f;
            if (offsetX > 0)
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + offsetX);
            if (offsetY > 0)
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + offsetY);

            bool isPausado = (statusContaAtual == "PAUSADO");
            ImVec4 corDestaque = isPausado ? ImVec4(1.0f, 0.72f, 0.15f, 1.0f) : ImVec4(1.0f, 0.32f, 0.32f, 1.0f);

            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.8f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 20.0f));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.06f, 0.09f, 0.14f, 0.96f));
            ImGui::PushStyleColor(ImGuiCol_Border, corDestaque);

            ImGui::BeginChild("##CardBloqueioZN", ImVec2(larguraCard, alturaCard), true);

            ImGui::TextColored(corDestaque, isPausado ? "ASSINATURA PAUSADA - SISTEMA ZN" : "ACESSO BLOQUEADO - SISTEMA ZN");
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::TextWrapped("Ola, %s.", nomeExibicaoAtual.c_str());
            ImGui::Spacing();

            if (!motivoBloqueioAtual.empty())
            {
                ImGui::TextWrapped("%s", motivoBloqueioAtual.c_str());
            }
            else
            {
                ImGui::TextWrapped("O acesso a este estabelecimento esta temporariamente suspenso. Entre em contato com o suporte para regularizar.");
            }

            ImGui::Spacing();
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.24f, 0.82f, 1.00f, 1.0f), "Suporte / Renovacao: sistemazn.com");
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // Botão Sair / Logout
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.12f, 0.15f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.62f, 0.18f, 0.22f, 1.00f));
            if (ImGui::Button("Sair / Voltar ao Login", ImVec2(-1.0f, 38.0f)))
            {
                usuarioLogado = false;
                cargoAtual = "";
                nomeExibicaoAtual = "";
                usuarioLogadoId = -1;
                tipoNegocioAtual = "";
                statusContaAtual = "ATIVO";
                motivoBloqueioAtual = "";
                diasParaVencerAtual = 9999;

                ResetarSessaoBarbearia();
                FecharTodasAsJanelasExclusivas();

                memset(loginUsuario, 0, sizeof(loginUsuario));
                memset(loginSenha, 0, sizeof(loginSenha));
                AplicarTema(TEMA_CORPORATIVO);
            }
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar();

            ImGui::EndChild();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(3);

            ImGui::End();
        }
        else
        {
            // Faz o Painel Principal acompanhar 100% da janela/navegador/celular em tempo real
            const ImGuiViewport *viewport = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(viewport->WorkPos);
            ImGui::SetNextWindowSize(viewport->WorkSize);

            ImGuiWindowFlags flagsPainel = ImGuiWindowFlags_NoCollapse |
                                           ImGuiWindowFlags_NoResize |
                                           ImGuiWindowFlags_NoMove |
                                           ImGuiWindowFlags_NoBringToFrontOnFocus;

            // Cria um título dinâmico com o nicho da empresa logada
            std::string tituloPainel = "Painel Principal - CRM (" + tipoNegocioAtual + ")###PainelPrincipalCRM";
            ImGui::Begin(tituloPainel.c_str(), NULL, flagsPainel);

            // --- DESENHA A FOTO DE FUNDO DO TEMA ATUAL ---
            ImVec2 posWin = ImGui::GetWindowPos();
            ImVec2 sizeWin = ImGui::GetWindowSize();

            if (g_TexturaFundoAtiva != 0)
            {
                ImGui::GetWindowDrawList()->AddImage(
                    (void *)(intptr_t)g_TexturaFundoAtiva,
                    posWin,
                    ImVec2(posWin.x + sizeWin.x, posWin.y + sizeWin.y),
                    ImVec2(0, 0), ImVec2(1, 1),
                    IM_COL32(255, 255, 255, 85));
            }

            // Cabeçalho responsivo (adapta o texto e o botão Gerenciar Estoque para celular ou monitor)
            float larguraDisponivelTopo = ImGui::GetContentRegionAvail().x;
            bool cabecalhoEstreito = (larguraDisponivelTopo < 680.0f);

            char textoBoasVindas[256];
            snprintf(textoBoasVindas, sizeof(textoBoasVindas), "Bem-vindo, %s! (Perfil: %s | Negocio: %s)",
                     nomeExibicaoAtual.c_str(), cargoAtual.c_str(), tipoNegocioAtual.c_str());

            if (cabecalhoEstreito)
            {
                ImGui::TextWrapped("%s", textoBoasVindas);
            }
            else
            {
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%s", textoBoasVindas);
            }

            if (cargoAtual != "ADMIN")
            {
                // --- BOTÃO DE ESTOQUE RESPONSIVO (APENAS PARA ESTABELECIMENTOS) ---
                float larguraBotaoEstoque = cabecalhoEstreito ? larguraDisponivelTopo : 210.0f;

                if (!cabecalhoEstreito)
                {
                    ImGui::SameLine();
                    float posXBotao = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - larguraBotaoEstoque;
                    ImGui::SetCursorPosX(posXBotao);
                }
                else
                {
                    ImGui::Spacing();
                }

                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.4f);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.07f, 0.28f, 0.46f, 0.94f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.11f, 0.40f, 0.65f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.05f, 0.22f, 0.36f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.24f, 0.82f, 1.00f, 0.88f));

                if (ImGui::Button("\xF0\x9F\x93\xA6 Gerenciar Estoque", ImVec2(larguraBotaoEstoque, 36.0f)))
                {
                    bool estavaAberto = showProdutosWindow;
                    FecharTodasAsJanelasExclusivas();
                    showProdutosWindow = !estavaAberto;
                }

                ImGui::PopStyleColor(4);
                ImGui::PopStyleVar(2);

                // === BANNER DE AVISO DE VENCIMENTO (3 DIAS OU MENOS) ===
                if (diasParaVencerAtual >= 0 && diasParaVencerAtual <= 3)
                {
                    ImGui::Spacing();
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.32f, 0.20f, 0.03f, 0.92f));
                    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.00f, 0.75f, 0.15f, 0.95f));
                    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
                    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.5f);

                    ImGui::BeginChild("##BannerAvisoVencimento", ImVec2(-1.0f, 38.0f), true, ImGuiWindowFlags_NoScrollbar);
                    if (diasParaVencerAtual == 0)
                    {
                        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.25f, 1.0f),
                                           "AVISO DE ASSINATURA: Sua mensalidade vence HOJE! Renove para evitar pausa automatica amanha.");
                    }
                    else
                    {
                        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.25f, 1.0f),
                                           "AVISO DE ASSINATURA: Faltam %d dia(s) para o vencimento da sua mensalidade.", diasParaVencerAtual);
                    }
                    ImGui::EndChild();

                    ImGui::PopStyleVar(2);
                    ImGui::PopStyleColor(2);
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                if (tipoNegocioAtual == "Barbearia")
                {
                    ImGui::TextColored(ImVec4(0.2f, 0.8f, 1.0f, 1.0f), "[Modulo Barbearia Ativo]");
                }
                else if (tipoNegocioAtual == "Restaurante" || tipoNegocioAtual == "Lanchonete")
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "[Modulo Alimentacao Ativo]");
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                if (tipoNegocioAtual == "Barbearia")
                {
                    CadeirasBarber();
                }
            }
            else
            {
                ImGui::Separator();
                ImGui::Spacing();

                RenderizarPainelAdmin(db, usuarioLogadoId);
            }

            // Respiro antes do rodapé para nunca colar no último card
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // =========================================================
            // RODAPÉ: SAIR / LOGOUT E SELETOR DE TEMA (ESTILO NEON ZN)
            // =========================================================
            ImGui::Spacing();
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.3f);

            // Botão Sair / Logout (Vermelho/Coral Neon)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.42f, 0.11f, 0.14f, 0.92f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.58f, 0.16f, 0.20f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.35f, 0.08f, 0.10f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.00f, 0.34f, 0.34f, 0.80f));

            if (ImGui::Button("Sair / Logout", ImVec2(130.0f, 34.0f)))
            {
                usuarioLogado = false;
                cargoAtual = "";
                nomeExibicaoAtual = "";
                usuarioLogadoId = -1;
                tipoNegocioAtual = "";
                statusContaAtual = "ATIVO";
                motivoBloqueioAtual = "";

                // Limpeza completa do contexto do módulo (evita vazamento entre sessões)
                ResetarSessaoBarbearia();
                FecharTodasAsJanelasExclusivas();

                showClientesWindow = false;
                showProdutosWindow = false;
                showManagerWindow = false;
                showAdvancedWindow = false;
                showFinanceiroWindow = false;
                abrir_modal_usuario = false;

                memset(loginUsuario, 0, sizeof(loginUsuario));
                memset(loginSenha, 0, sizeof(loginSenha));

                // Volta ao tema padrão na tela de login
                AplicarTema(TEMA_CORPORATIVO);
            }
            ImGui::PopStyleColor(4);

            // Alinha no mesmo nível, no rodapé
            ImGui::SameLine(0.0f, 12.0f);

            // Botão Tema (Ciano / Azul Neon)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.07f, 0.26f, 0.42f, 0.92f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.11f, 0.38f, 0.60f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.05f, 0.20f, 0.34f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.80f, 1.00f, 0.85f));

            if (ImGui::Button("🎨 Tema", ImVec2(98.0f, 34.0f)))
            {
                ImGui::OpenPopup("PopupSeletorTema");
            }
            ImGui::PopStyleColor(4);
            ImGui::PopStyleVar(2);

            // Popup Seletor de Tema estilizado no padrão escuro/neon
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 12.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.4f);
            ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.05f, 0.08f, 0.12f, 0.98f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.80f, 1.00f, 0.85f));

            if (ImGui::BeginPopup("PopupSeletorTema"))
            {
                RenderizarSeletorTemaPorNicho(usuarioLogadoId, tipoNegocioAtual, cargoAtual);
                ImGui::EndPopup();
            }

            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(3);

            ImGui::Dummy(ImVec2(0.0f, 10.0f)); // Margem final para rolagem confortável no celular
            ImGui::End();                      // Fecha a janela do Painel Principal
        }

        // --- JANELAS DOS MÓDULOS DE CRM ---
        if (showClientesWindow)
        {
            RenderizarJanelaClientes(&showClientesWindow, usuarioLogadoId, tipoNegocioAtual);
        }

        if (showProdutosWindow)
        {
            RenderizarJanelaProdutos(&showProdutosWindow, usuarioLogadoId, tipoNegocioAtual);
        }

        // --- MODAL GLOBAL DO PIX ---
        RenderizarModalReceberPix();
        RenderizarModalFechamento(db);

        // Renderização OpenGL / GLFW
        ImGui::Render();
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.1f, 0.1f, 0.15f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    // Encerramento
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    fecharBanco(); // Fecha o banco de dados SQLite antes de sair
    return 0;
}