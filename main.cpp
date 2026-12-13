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
int usuarioLogadoId = -1;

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

            // Assim que o usuario acabar de logar, vincula o ID, carrega o Pix e restaura o tema salvo da conta
            if (usuarioLogado)
            {
                ctx.usuarioLogadoId = usuarioLogadoId;
                InicializarDadosPix(db);
                AplicarTemaPorNicho(tipoNegocioAtual, cargoAtual, obterTemaUsuario(usuarioLogadoId));
            }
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

                if (ImGui::Button("\xF0\x9F\x93\xA6 Gerenciar Estoque", ImVec2(larguraBotaoEstoque, 32.0f)))
                {
                    bool estavaAberto = showProdutosWindow;
                    FecharTodasAsJanelasExclusivas();
                    showProdutosWindow = !estavaAberto;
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

            // Botão de Logout comum a todos
            if (ImGui::Button("Sair / Logout", ImVec2(125, 32)))
            {
                usuarioLogado = false;
                cargoAtual = "";
                nomeExibicaoAtual = "";
                usuarioLogadoId = -1;
                tipoNegocioAtual = "";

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

            // Alinha no mesmo nível, no rodapé
            ImGui::SameLine(0.0f, 12.0f);

            if (ImGui::Button("Tema", ImVec2(85, 32)))
            {
                ImGui::OpenPopup("PopupSeletorTema");
            }

            if (ImGui::BeginPopup("PopupSeletorTema"))
            {
                RenderizarSeletorTemaPorNicho(usuarioLogadoId, tipoNegocioAtual, cargoAtual);
                ImGui::EndPopup();
            }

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