#include "modulo_barbearia.h"
#include "telas.h"
#include "banco.h"
#include "crm_produtos.h"
#include "modulos.h"

#include "imgui.h"
#include "sqlite3.h"

#include <string>
#include <vector>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <chrono>
#include <iomanip>
#include <sstream>

struct BarbeiroInfo
{
    int id;
    std::string nome;
};

struct RegistroHistorico
{
    std::string cliente;
    std::string servico;
    float valor;
    std::string data;
};

struct ItemEstoqueCombo
{
    int id;
    std::string nome;
    float preco;
    int qtdEstoque;
};

struct ServicoCatalogoItem
{
    int id;
    std::string nome;
    double valor;
};

// Variáveis globais para armazenar o estado do sistema
std::map<int, std::vector<ItemComandaLancado>> g_ComandasPorCadeira;

// Cache de texturas para carregar cada arquivo apenas uma vez
static std::map<std::string, GLuint> g_cacheTexturasBarbeiros;

CadeirasContext ctx;

// Variável para armazenar a lista na memória e o faturamento total acumulado
std::vector<RegistroHistorico> listaHistoricoCadeira;
float faturamentoTotalHistorico = 0.0f;

float faturamentoDiarioCadeira = 0.0f;

static bool g_abrirModalCatalogoServicos = false;

std::string ObterDataAtualTelas()
{
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm;
#if defined(_MSC_VER) || defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%d");
    return oss.str();
}

GLuint ObterOuCarregarTextura(const std::string &caminhoArquivo)
{
    if (caminhoArquivo.empty())
        return 0;

    if (g_cacheTexturasBarbeiros.find(caminhoArquivo) != g_cacheTexturasBarbeiros.end())
        return g_cacheTexturasBarbeiros[caminhoArquivo];

    int larg = 0, alt = 0;
    GLuint textureID = CarregarTexturaImagem(caminhoArquivo.c_str(), &larg, &alt);
    if (textureID != 0)
        g_cacheTexturasBarbeiros[caminhoArquivo] = textureID;

    return textureID;
}

// ========================== FUNÇÕES DA CADEIRA E BARBEIRO ==========================
// ===================================================================================

// Função auxiliar pequena para deixar o título do card em maiúsculas com acentuação segura
static std::string ParaMaiusculoPT(std::string texto)
{
    for (char &c : texto)
    {
        c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    }
    return texto;
}

void CadeirasBarber()
{
    time_t agora = time(0);
    tm *ltm = localtime(&agora);
    char bufferDataHoje[11];
    sprintf(bufferDataHoje, "%04d-%02d-%02d", 1900 + ltm->tm_year, 1 + ltm->tm_mon, ltm->tm_mday);
    std::string dataHojeStr(bufferDataHoje);

    // Termos dinâmicos configurados para esta conta (com fallback seguro)
    std::string termoPosto = ctx.nomePosto.empty() ? "Estacao" : ctx.nomePosto;
    std::string termoProf = ctx.nomeProfissional.empty() ? "Profissional" : ctx.nomeProfissional;
    std::string termoPostoMaiusculo = ParaMaiusculoPT(termoPosto);

    // --- BUSCAR PROFISSIONAIS / POSTOS ISOLADOS POR CONTA ---
    struct BarbeiroInfoLocal
    {
        int id;
        int numeroOrdem; // Mantém o número real da estação mesmo quando filtrado
        std::string nome;
        std::string fotoPath;
    };

    std::vector<BarbeiroInfoLocal> listaBarbeiros;
    const char *sqlSelectBarbeiros = "SELECT id, nome, foto_path FROM barbeiros WHERE usuario_id = ?;";
    sqlite3_stmt *stmtBarbeiros = nullptr;
    if (sqlite3_prepare_v2(db, sqlSelectBarbeiros, -1, &stmtBarbeiros, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmtBarbeiros, 1, ctx.usuarioLogadoId);

        int contadorOrdem = 1;
        while (sqlite3_step(stmtBarbeiros) == SQLITE_ROW)
        {
            int id = sqlite3_column_int(stmtBarbeiros, 0);
            const unsigned char *nome = sqlite3_column_text(stmtBarbeiros, 1);
            const unsigned char *foto = sqlite3_column_text(stmtBarbeiros, 2);

            listaBarbeiros.push_back({id,
                                      contadorOrdem++,
                                      nome ? std::string((const char *)nome) : "",
                                      foto ? std::string((const char *)foto) : ""});
        }
        sqlite3_finalize(stmtBarbeiros);
    }

    // Estado do filtro rápido por sessão (0 = Mostrar Todas)
    static int filtroBarbeiroId = 0;
    static int ultimoUsuarioFiltro = -1;
    if (ultimoUsuarioFiltro != ctx.usuarioLogadoId)
    {
        filtroBarbeiroId = 0;
        ultimoUsuarioFiltro = ctx.usuarioLogadoId;
    }

    // Valida se o ID filtrado ainda existe (caso a cadeira tenha sido excluída)
    if (filtroBarbeiroId != 0)
    {
        bool encontrado = false;
        for (const auto &b : listaBarbeiros)
        {
            if (b.id == filtroBarbeiroId)
            {
                encontrado = true;
                break;
            }
        }
        if (!encontrado)
            filtroBarbeiroId = 0;
    }

    // --- BARRA SUPERIOR RESPONSIVA ---
    float larguraTotalBarra = ImGui::GetContentRegionAvail().x;
    float espacamentoBarra = ImGui::GetStyle().ItemSpacing.x;
    bool modoTelaEstreita = (larguraTotalBarra < 520.0f);

    std::string labelBtnAdd = "+ Adicionar " + termoPosto + "##btnMainAdd";
    float larguraBtnAdd = modoTelaEstreita
                              ? larguraTotalBarra
                              : std::max(165.0f, ImGui::CalcTextSize(("+ Adicionar " + termoPosto).c_str()).x + 28.0f);

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.6f, 0.3f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.3f, 0.7f, 0.4f, 1.0f));

    if (ImGui::Button(labelBtnAdd.c_str(), ImVec2(larguraBtnAdd, 32)))
    {
        FecharTodasAsJanelasExclusivas();
        ctx.modalAdicionar = true;
    }
    ImGui::PopStyleColor(2);

    if (!modoTelaEstreita)
        ImGui::SameLine();

    float larguraBtnPix = modoTelaEstreita ? (larguraTotalBarra - espacamentoBarra) * 0.5f : 135.0f;

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.4f, 0.7f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.3f, 0.5f, 0.8f, 1.0f));

    if (ImGui::Button("Configurar Pix##btnConfigPix", ImVec2(larguraBtnPix, 32)))
    {
        FecharTodasAsJanelasExclusivas();
        ctx.modalConfigPix = true;
    }
    ImGui::PopStyleColor(2);

    ImGui::SameLine();
    float larguraBtnVerPix = modoTelaEstreita ? (larguraTotalBarra - espacamentoBarra) * 0.5f : 155.0f;

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.50f, 0.10f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.60f, 0.20f, 1.0f));

    if (ImGui::Button("📱 Ver / Copiar Pix##btnVerPix", ImVec2(larguraBtnVerPix, 32)))
    {
        FecharTodasAsJanelasExclusivas();
        ctx.modalReceberPix = true;
    }
    ImGui::PopStyleColor(2);

    // --- BARRA DE FILTRO RÁPIDO (IDEAL PARA USO COMPARTILHADO NO CELULAR / BALCÃO) ---
    if (listaBarbeiros.size() > 1)
    {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.08f, 0.10f, 0.14f, 0.85f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);

        if (ImGui::BeginChild("barra_filtro_estacoes", ImVec2(-1.0f, 40.0f), true, ImGuiWindowFlags_HorizontalScrollbar))
        {
            ImGui::SetCursorPosY((40.0f - 26.0f) * 0.5f);

            // Botão "Todas"
            bool todasAtivo = (filtroBarbeiroId == 0);
            ImGui::PushStyleColor(ImGuiCol_Button, todasAtivo ? ImVec4(0.18f, 0.62f, 0.35f, 1.0f) : ImVec4(0.16f, 0.20f, 0.27f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, todasAtivo ? ImVec4(0.24f, 0.72f, 0.42f, 1.0f) : ImVec4(0.24f, 0.30f, 0.40f, 1.0f));
            if (ImGui::Button("Todas##filtro_todas", ImVec2(72.0f, 26.0f)))
            {
                filtroBarbeiroId = 0;
            }
            ImGui::PopStyleColor(2);

            // Botões individuais por estação/profissional
            for (const auto &b : listaBarbeiros)
            {
                ImGui::SameLine(0.0f, 6.0f);
                bool ativo = (filtroBarbeiroId == b.id);

                std::string labelFiltro = std::to_string(b.numeroOrdem) + " - " + (b.nome.empty() ? termoPosto : b.nome) + "##filtro_" + std::to_string(b.id);
                float largBtnFiltro = std::max(85.0f, ImGui::CalcTextSize((std::to_string(b.numeroOrdem) + " - " + b.nome).c_str()).x + 22.0f);

                ImGui::PushStyleColor(ImGuiCol_Button, ativo ? ImVec4(0.18f, 0.62f, 0.35f, 1.0f) : ImVec4(0.16f, 0.20f, 0.27f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ativo ? ImVec4(0.24f, 0.72f, 0.42f, 1.0f) : ImVec4(0.24f, 0.30f, 0.40f, 1.0f));
                if (ImGui::Button(labelFiltro.c_str(), ImVec2(largBtnFiltro, 26.0f)))
                {
                    filtroBarbeiroId = b.id;
                }
                ImGui::PopStyleColor(2);
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Monta a lista efetiva que será renderizada na tela (todas ou apenas a filtrada)
    std::vector<BarbeiroInfoLocal> listaExibicao;
    for (const auto &b : listaBarbeiros)
    {
        if (filtroBarbeiroId == 0 || b.id == filtroBarbeiroId)
            listaExibicao.push_back(b);
    }

    // --- GRID RESPONSIVO + ISOLAMENTO VERTICAL NO CELULAR ---
    if (listaExibicao.empty())
    {
        ImGui::TextDisabled("Nenhum registro cadastrado (%s / %s). Clique em '+ Adicionar %s'.",
                            termoPosto.c_str(), termoProf.c_str(), termoPosto.c_str());
    }
    else
    {
        int totalItens = (int)listaExibicao.size();
        float larguraDisponivel = ImGui::GetContentRegionAvail().x;
        float espacamento = 16.0f;

        // Parâmetros confortáveis para celular, notebook e monitor grande
        float larguraMinCard = 290.0f;
        float larguraMaxCard = 410.0f;

        int colunasQueCabem = (int)((larguraDisponivel + espacamento) / (larguraMinCard + espacamento));
        if (colunasQueCabem < 1)
            colunasQueCabem = 1;

        int colunasNaLinha = std::min(totalItens, colunasQueCabem);
        float larguraCard = (larguraDisponivel - (espacamento * (colunasNaLinha - 1))) / colunasNaLinha;

        if (larguraCard > larguraMaxCard)
            larguraCard = larguraMaxCard;

        if (larguraDisponivel < larguraMinCard)
            larguraCard = std::max(240.0f, larguraDisponivel);

        // Centraliza o bloco de cards se sobrar espaço lateral
        float larguraTotalBloco = (larguraCard * colunasNaLinha) + (espacamento * (colunasNaLinha - 1));
        float margemEsquerdaBloco = (larguraDisponivel > larguraTotalBloco) ? (larguraDisponivel - larguraTotalBloco) * 0.5f : 0.0f;
        float posXInicial = ImGui::GetCursorPosX() + margemEsquerdaBloco;

        float alturaCard = 365.0f;

        // Respiro vertical generoso no celular (1 coluna) para não mostrar o card de baixo
        float alturaDisponivelViewport = ImGui::GetContentRegionAvail().y;
        float espacamentoVertical = (colunasNaLinha == 1)
                                        ? std::max(140.0f, (alturaDisponivelViewport - alturaCard) * 0.85f)
                                        : 20.0f;

        for (size_t i = 0; i < listaExibicao.size(); i++)
        {
            int colunaAtual = (int)(i % colunasNaLinha);

            if (colunaAtual == 0)
            {
                if (i > 0)
                    ImGui::Dummy(ImVec2(0.0f, espacamentoVertical));
                ImGui::SetCursorPosX(posXInicial);
            }
            else
            {
                ImGui::SameLine(0.0f, espacamento);
            }

            int barbeiroID = listaExibicao[i].id;
            ImGui::PushID(barbeiroID);

            // 1. LER O STATUS ATUAL DO PROFISSIONAL ANTES DE DEFINIR OS ESTILOS
            std::string statusAtualStr = "Livre";
            std::string sqlStatus = "SELECT status_atendimento FROM barbeiros WHERE id = " + std::to_string(barbeiroID) + ";";
            sqlite3_stmt *stmtStatus = nullptr;
            if (sqlite3_prepare_v2(db, sqlStatus.c_str(), -1, &stmtStatus, nullptr) == SQLITE_OK)
            {
                if (sqlite3_step(stmtStatus) == SQLITE_ROW)
                {
                    const unsigned char *val = sqlite3_column_text(stmtStatus, 0);
                    if (val)
                        statusAtualStr = reinterpret_cast<const char *>(val);
                }
                sqlite3_finalize(stmtStatus);
            }

            bool temAtrasado = ChecarAgendamentoAtrasado(db, barbeiroID);
            bool temAtendimentoIniciado = false;
            std::string sqlTolerancia = "SELECT 1 FROM agendamentos WHERE barbeiro_id = ? "
                                        "AND datetime(data_hora) <= datetime('now', 'localtime') "
                                        "AND datetime(data_hora) >= datetime('now', 'localtime', '-10 minutes') LIMIT 1;";
            sqlite3_stmt *stmtTol = nullptr;
            if (sqlite3_prepare_v2(db, sqlTolerancia.c_str(), -1, &stmtTol, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_int(stmtTol, 1, barbeiroID);
                if (sqlite3_step(stmtTol) == SQLITE_ROW)
                {
                    temAtendimentoIniciado = true;
                }
                sqlite3_finalize(stmtTol);
            }

            bool estaAtrasado = temAtrasado || (statusAtualStr == "Atrasado" || statusAtualStr == "atrasado");
            bool estaEmAtendimento = !estaAtrasado && (temAtendimentoIniciado || statusAtualStr == "Ocupado" || statusAtualStr == "Em Atendimento");
            bool estaLivre = !estaAtrasado && !estaEmAtendimento && (statusAtualStr == "Livre" || statusAtualStr == "livre");

            // 2. DEFINIR A COR DA BORDA COM BASE NO STATUS
            ImVec4 corBordaDinamica;
            if (estaAtrasado)
                corBordaDinamica = ImVec4(1.0f, 0.25f, 0.25f, 0.95f); // Vermelho Alerta
            else if (estaEmAtendimento)
                corBordaDinamica = ImVec4(0.95f, 0.70f, 0.15f, 0.95f); // Amarelo/Dourado Atendimento
            else
                corBordaDinamica = ImVec4(0.20f, 0.85f, 0.40f, 0.95f); // Verde Livre

            // 3. APLICAR OS ESTILOS DA BORDA E DO CONTAINER
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 2.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
            ImGui::PushStyleColor(ImGuiCol_Border, corBordaDinamica);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.06f, 0.07f, 0.10f, 0.95f));

            std::string idContainerCadeira = "container_cadeira_" + std::to_string(barbeiroID);
            if (ImGui::BeginChild(idContainerCadeira.c_str(), ImVec2(larguraCard, alturaCard), true, ImGuiWindowFlags_NoScrollbar))
            {
                // Renderizar foto no fundo do card (se houver)
                if (!listaExibicao[i].fotoPath.empty())
                {
                    GLuint texID = ObterOuCarregarTextura(listaExibicao[i].fotoPath);
                    if (texID != 0)
                    {
                        ImVec2 minPos = ImGui::GetWindowPos();
                        ImVec2 maxPos = ImVec2(minPos.x + ImGui::GetWindowWidth(), minPos.y + ImGui::GetWindowHeight());
                        ImU32 corFotoDestaque = IM_COL32(255, 255, 255, 110);

                        ImGui::GetWindowDrawList()->AddImage(
                            (void *)(intptr_t)texID,
                            minPos,
                            maxPos,
                            ImVec2(0, 0),
                            ImVec2(1, 1),
                            corFotoDestaque);
                    }
                }

                std::string proximoCliente = buscarProximoAgendamento(db, barbeiroID, dataHojeStr);

                // ==========================================
                // CONTEÚDO VISUAL INTERNO DO POSTO / ESTAÇÃO
                // ==========================================

                // A. Título Dinâmico Centralizado com Número Real da Estação
                char tituloPosto[64];
                snprintf(tituloPosto, sizeof(tituloPosto), "%s %d", termoPostoMaiusculo.c_str(), listaExibicao[i].numeroOrdem);
                float larguraColuna = ImGui::GetContentRegionAvail().x;
                float larguraTextoPosto = ImGui::CalcTextSize(tituloPosto).x;

                float startXPosto = (larguraColuna > larguraTextoPosto) ? (larguraColuna - larguraTextoPosto) * 0.5f : 0.0f;
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + startXPosto);
                ImGui::Text("%s", tituloPosto);
                ImGui::Separator();

                ImGui::Spacing();

                // B. Card do Profissional Dinâmico
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.05f, 0.05f, 0.08f, 0.85f));
                std::string idCardBarbeiro = "card_barbeiro_" + std::to_string(barbeiroID);
                if (ImGui::BeginChild(idCardBarbeiro.c_str(), ImVec2(-1.0f, 42.0f), true, ImGuiWindowFlags_NoScrollbar))
                {
                    std::string labelProfStr = termoProf + ": ";
                    const char *labelProf = labelProfStr.c_str();
                    const char *nomeProf = listaExibicao[i].nome.c_str();

                    float labelWidth = ImGui::CalcTextSize(labelProf).x;
                    float nameWidth = ImGui::CalcTextSize(nomeProf).x;
                    float totalWidthProf = labelWidth + nameWidth;
                    float availWidthProf = ImGui::GetContentRegionAvail().x;

                    float startX = (availWidthProf > totalWidthProf) ? (availWidthProf - totalWidthProf) * 0.5f : 0.0f;
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + startX);
                    ImGui::SetCursorPosY((42.0f - ImGui::GetTextLineHeight()) * 0.5f);

                    ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "%s", labelProf);
                    ImGui::SameLine(0, 0);
                    ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "%s", nomeProf);
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();

                ImGui::Spacing();

                // C. Rótulo "Próximo Agendamento:" Centralizado e Destacado em Amarelo
                const char *tituloProx = "Próximo Agendamento:";
                float tituloWidth = ImGui::CalcTextSize(tituloProx).x;
                float availWidthWindow = ImGui::GetContentRegionAvail().x;
                float startXTitulo = (availWidthWindow > tituloWidth) ? (availWidthWindow - tituloWidth) * 0.5f : 0.0f;

                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + startXTitulo);
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", tituloProx);

                ImGui::Spacing();

                // D. Card do Próximo Cliente (Horário + Nome com Destaque)
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.07f, 0.08f, 0.10f, 0.95f));
                std::string idCardProx = "card_prox_" + std::to_string(barbeiroID);
                if (ImGui::BeginChild(idCardProx.c_str(), ImVec2(-1.0f, 48.0f), true, ImGuiWindowFlags_NoScrollbar))
                {
                    float availWidthProx = ImGui::GetContentRegionAvail().x;

                    if (proximoCliente.empty() || proximoCliente == "Nenhum agendamento próximo")
                    {
                        const char *textNenhum = "Nenhum agendamento próximo";
                        float textWidth = ImGui::CalcTextSize(textNenhum).x;
                        float startX = (availWidthProx > textWidth) ? (availWidthProx - textWidth) * 0.5f : 0.0f;

                        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + startX);
                        ImGui::SetCursorPosY((48.0f - ImGui::GetTextLineHeight()) * 0.5f);
                        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "%s", textNenhum);
                    }
                    else
                    {
                        size_t posHifen = proximoCliente.find(" - ");
                        if (posHifen != std::string::npos)
                        {
                            std::string horaStr = proximoCliente.substr(0, posHifen + 3);
                            std::string nomeStr = proximoCliente.substr(posHifen + 3);

                            float widthHora = ImGui::CalcTextSize(horaStr.c_str()).x;
                            float widthNome = ImGui::CalcTextSize(nomeStr.c_str()).x;
                            float totalWidth = widthHora + widthNome;

                            float startX = (availWidthProx > totalWidth) ? (availWidthProx - totalWidth) * 0.5f : 0.0f;

                            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + startX);
                            ImGui::SetCursorPosY((48.0f - ImGui::GetTextLineHeight()) * 0.5f);

                            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.30f, 1.0f), "%s", horaStr.c_str());
                            ImGui::SameLine(0, 0);
                            ImGui::TextColored(ImVec4(1.0f, 1.0f, 1.0f, 1.0f), "%s", nomeStr.c_str());
                        }
                        else
                        {
                            float textWidth = ImGui::CalcTextSize(proximoCliente.c_str()).x;
                            float startX = (availWidthProx > textWidth) ? (availWidthProx - textWidth) * 0.5f : 0.0f;

                            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + startX);
                            ImGui::SetCursorPosY((48.0f - ImGui::GetTextLineHeight()) * 0.5f);
                            ImGui::TextColored(ImVec4(0.95f, 0.95f, 0.95f, 1.00f), "%s", proximoCliente.c_str());
                        }
                    }
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();

                ImGui::Spacing();

                // E. Status Visual Centralizado e Destacado
                const char *textoStatus = estaAtrasado ? "● ATRASADO!" : (estaEmAtendimento ? "● Em Atendimento" : "● Livre");
                ImVec4 corStatus = estaAtrasado ? ImVec4(1.0f, 0.3f, 0.3f, 1.0f) : (estaEmAtendimento ? ImVec4(0.9f, 0.7f, 0.1f, 1.0f) : ImVec4(0.2f, 0.9f, 0.4f, 1.0f));

                float larguraTextoStatus = ImGui::CalcTextSize(textoStatus).x;
                float startXStatus = (larguraColuna > larguraTextoStatus) ? (larguraColuna - larguraTextoStatus) * 0.5f : 0.0f;
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + startXStatus);
                ImGui::TextColored(corStatus, "%s", textoStatus);

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                // F. Botões de Ação Principais
                if (!estaLivre)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.60f, 0.10f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.70f, 0.20f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.75f, 0.50f, 0.00f, 1.0f));

                    if (ImGui::Button("🧾 Fechar Comanda / Pagamento##btnComandaPadrao", ImVec2(-1.0f, 34.0f)))
                    {
                        FecharTodasAsJanelasExclusivas();
                        ctx.cadeiraSelecionadaID = barbeiroID;
                        ctx.modalFechamento = true;
                    }
                    ImGui::PopStyleColor(3);
                }
                else
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.6f, 0.3f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.3f, 0.7f, 0.4f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.1f, 0.5f, 0.2f, 1.0f));

                    if (ImGui::Button("Registrar Encaixe##btnStatus", ImVec2(-1.0f, 34.0f)))
                    {
                        FecharTodasAsJanelasExclusivas();
                        ctx.cadeiraSelecionadaParaEncaixe = barbeiroID;
                        ctx.modalEncaixe = true;
                    }
                    ImGui::PopStyleColor(3);
                }

                ImGui::Spacing();
                if (ImGui::Button("Gerenciar / Agendar", ImVec2(-1.0f, 34.0f)))
                {
                    FecharTodasAsJanelasExclusivas();

                    ctx.cadeiraSelecionadaID = barbeiroID;
                    memset(ctx.nomeCliente, 0, sizeof(ctx.nomeCliente));
                    memset(ctx.telefoneCliente, 0, sizeof(ctx.telefoneCliente));
                    memset(ctx.obsServico, 0, sizeof(ctx.obsServico));
                    ctx.mensagemErroConflito.clear();
                    ctx.mostrandoHistorico = false;
                    ctx.modalGerenciar = true;
                }

                ImGui::Spacing();

                // G. Botões Secundários Lado a Lado (Foto, Editar e Excluir)
                float larguraDisponivelCard = ImGui::GetContentRegionAvail().x;
                float espacamentoItem = ImGui::GetStyle().ItemSpacing.x;
                float larguraBotaoTerca = (larguraDisponivelCard - (espacamentoItem * 2.0f)) / 3.0f;

                // --- BOTÃO FOTO ---
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.4f, 0.6f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.3f, 0.5f, 0.7f, 1.0f));
                if (ImGui::Button("📷 Foto", ImVec2(larguraBotaoTerca, 30.0f)))
                {
                    FecharTodasAsJanelasExclusivas();

                    ctx.cadeiraSelecionadaID = barbeiroID;
                    memset(ctx.caminhoFotoInput, 0, sizeof(ctx.caminhoFotoInput));
                    ctx.modalAdicionarFoto = true;
                }
                ImGui::PopStyleColor(2);

                ImGui::SameLine();

                // --- BOTÃO EDITAR ---
                if (ImGui::Button("Editar", ImVec2(larguraBotaoTerca, 30.0f)))
                {
                    FecharTodasAsJanelasExclusivas();

                    ctx.cadeiraSelecionadaID = barbeiroID;
                    snprintf(ctx.editNomeBarbeiro, sizeof(ctx.editNomeBarbeiro), "%s", listaExibicao[i].nome.c_str());
                    ctx.modalEditar = true;
                }

                ImGui::SameLine();

                // --- BOTÃO EXCLUIR ---
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.7f, 0.2f, 0.2f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.8f, 0.3f, 0.3f, 1.0f));
                if (ImGui::Button("Excluir", ImVec2(larguraBotaoTerca, 30.0f)))
                {
                    FecharTodasAsJanelasExclusivas();

                    ctx.cadeiraSelecionadaID = barbeiroID;
                    memset(ctx.senhaExclusao, 0, sizeof(ctx.senhaExclusao));
                    ctx.erroSenhaExclusao.clear();
                    ctx.modalExcluir = true;
                }
                ImGui::PopStyleColor(2);
            }
            ImGui::EndChild();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(2);

            ImGui::PopID();
        }
    }

    // RENDERIZADORES DE MODAIS
    RenderizarModalAdicionarCadeira(db);
    RenderizarModalEditarCadeira(db);
    RenderizarModalEncaixeRapido(db);
    RenderizarModalGerenciarCadeira(db);
    RenderizarModalExcluirCadeira(db);
    RenderizarModalAlertaAtraso();
    RenderizarModalConfigPix(db);
    RenderizarModalAdicionarFoto(db);
}

void CarregarHistoricoCadeira(sqlite3 *db, int usuarioId, int cadeiraID, int dias)
{
    listaHistoricoCadeira.clear();
    faturamentoTotalHistorico = 0.0f;
    faturamentoDiarioCadeira = 0.0f;

    if (!db)
        return;

    std::string queryHist;

    // Agrupa os itens da mesma comanda (mesma data/hora e cliente) filtrando pela conta E pela cadeira
    if (dias > 0)
    {
        queryHist = "SELECT cliente, "
                    "GROUP_CONCAT(REPLACE(servico, '[Produto] ', ''), ' + '), "
                    "SUM(valor), "
                    "data "
                    "FROM faturamento_historico "
                    "WHERE usuario_id = ? AND barbeiro_id = ? AND data >= date('now', '-' || ? || ' days') "
                    "GROUP BY data, cliente "
                    "ORDER BY data DESC;";
    }
    else
    {
        queryHist = "SELECT cliente, "
                    "GROUP_CONCAT(REPLACE(servico, '[Produto] ', ''), ' + '), "
                    "SUM(valor), "
                    "data "
                    "FROM faturamento_historico "
                    "WHERE usuario_id = ? AND barbeiro_id = ? "
                    "GROUP BY data, cliente "
                    "ORDER BY data DESC;";
    }

    sqlite3_stmt *stmtHist = nullptr;

    if (sqlite3_prepare_v2(db, queryHist.c_str(), -1, &stmtHist, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmtHist, 1, usuarioId);
        sqlite3_bind_int(stmtHist, 2, cadeiraID);

        if (dias > 0)
        {
            sqlite3_bind_int(stmtHist, 3, dias);
        }

        // Pega a data de hoje do sistema uma única vez antes do loop
        time_t agora = time(0);
        tm *ltm = localtime(&agora);
        char hojeStr[11];
        sprintf(hojeStr, "%04d-%02d-%02d", 1900 + ltm->tm_year, 1 + ltm->tm_mon, ltm->tm_mday);
        std::string strHoje(hojeStr);

        while (sqlite3_step(stmtHist) == SQLITE_ROW)
        {
            RegistroHistorico reg;
            const char *cli = (const char *)sqlite3_column_text(stmtHist, 0);
            const char *srv = (const char *)sqlite3_column_text(stmtHist, 1);
            double val = sqlite3_column_double(stmtHist, 2);
            const char *dt = (const char *)sqlite3_column_text(stmtHist, 3);

            reg.cliente = cli ? cli : "";
            reg.servico = srv ? srv : "";
            reg.valor = (float)val;
            reg.data = dt ? dt : "";

            faturamentoTotalHistorico += reg.valor;

            if (reg.data.length() >= 10 && reg.data.substr(0, 10) == strHoje)
            {
                faturamentoDiarioCadeira += reg.valor;
            }

            listaHistoricoCadeira.push_back(reg);
        }
        sqlite3_finalize(stmtHist);
    }
}

bool ChecarAgendamentoAtrasado(sqlite3 *db, int barbeiroID)
{
    // Pega o agendamento de HOJE mais antigo que já passou do horário
    const char *sql = "SELECT data_hora FROM agendamentos "
                      "WHERE barbeiro_id = ? AND date(data_hora) = date('now', 'localtime') "
                      "ORDER BY data_hora ASC LIMIT 1;";

    sqlite3_stmt *stmt = nullptr;
    bool atrasado = false;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, barbeiroID);

        if (sqlite3_step(stmt) == SQLITE_ROW)
        {
            const char *dataHoraStr = (const char *)sqlite3_column_text(stmt, 0);

            if (dataHoraStr)
            {
                int ano = 0, mes = 0, dia = 0, hora = 0, min = 0;

                if (sscanf(dataHoraStr, "%d-%d-%d %d:%d", &ano, &mes, &dia, &hora, &min) >= 5)
                {
                    struct tm tmAgendado = {};
                    tmAgendado.tm_year = ano - 1900;
                    tmAgendado.tm_mon = mes - 1;
                    tmAgendado.tm_mday = dia;
                    tmAgendado.tm_hour = hora;
                    tmAgendado.tm_min = min;
                    tmAgendado.tm_isdst = -1;

                    time_t tempoAgendado = mktime(&tmAgendado);
                    time_t tempoAgora = time(nullptr);

                    double diferencaSegundos = difftime(tempoAgora, tempoAgendado);

                    // Só considera ATRASADO se o horário já começou (diferenca > 0)
                    // E se ultrapassou os 10 minutos de tolerância (> 600 segundos)
                    if (diferencaSegundos > 600)
                    {
                        atrasado = true;
                    }
                }
            }
        }
        sqlite3_finalize(stmt);
    }

    return atrasado;
}

void RenderizarModalAlertaAtraso()
{
    if (ctx.modalAlertaAtraso)
    {
        ImGui::OpenPopup("Atenção: Atraso Pendente##ModalAlerta");
    }

    if (ImGui::BeginPopupModal("Atenção: Atraso Pendente##ModalAlerta", &ctx.modalAlertaAtraso, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "CRÍTICO: Cadeira Travada!");
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Text("Esta cadeira não pode ser liberada manualmente porque existe um");
        ImGui::Text("agendamento anterior que ainda não foi concluído ou excluído.");
        ImGui::Spacing();
        ImGui::TextDisabled("Ação necessária:");
        ImGui::Text("1. Clique em 'Gerenciar / Agendar' na cadeira.");
        ImGui::Text("2. Clique em 'Feito' ou 'Excluir' no agendamento pendente.");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Button("Entendido", ImVec2(120, 0)))
        {
            ctx.modalAlertaAtraso = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void RenderizarModalFechamento(sqlite3 *db)
{
    if (!ctx.modalFechamento)
        return;

    auto &comandaDaCadeira = g_ComandasPorCadeira[ctx.cadeiraSelecionadaID];

    ImGui::SetNextWindowSize(ImVec2(540, 680), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f - 270.0f,
                                   ImGui::GetIO().DisplaySize.y * 0.5f - 340.0f),
                            ImGuiCond_Appearing);

    ImDrawList *draw_list = ImGui::GetBackgroundDrawList();
    draw_list->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 160));

    static float valorServico = 0.0f;
    static int ultimoBarbeiroCarregado = -1;
    static int selectedProdIdx = 0;
    static int qtdAdicionar = 1;
    static bool mostrarAvisoEstoqueComanda = false;
    static std::string msgErroEstoqueComanda = "";

    if (ImGui::Begin("Fechamento de Comanda e Pagamento##ModalFechamento", &ctx.modalFechamento, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::SetWindowFocus();

        ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.3f, 1.0f), "🧾 FECHAMENTO DE COMANDA - CADEIRA %d", ctx.cadeiraSelecionadaID);
        ImGui::Separator();
        ImGui::Spacing();

        sqlite3 *dbAtivo = (db != nullptr) ? db : ::db;

        // --- 1. VALOR DO SERVIÇO PRINCIPAL ---
        if (ultimoBarbeiroCarregado != ctx.cadeiraSelecionadaID)
        {
            bool encontrouValor = false;

            std::string sqlValor = "SELECT valor FROM agendamentos WHERE barbeiro_id = ? "
                                   "ORDER BY data_hora ASC LIMIT 1;";
            "SELECT valor FROM agendamentos WHERE usuario_id = ? AND barbeiro_id = ? ORDER BY data_hora ASC LIMIT 1;";

            sqlite3_stmt *stmtVal = nullptr;
            if (dbAtivo && sqlite3_prepare_v2(dbAtivo, sqlValor.c_str(), -1, &stmtVal, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_int(stmtVal, 1, ctx.cadeiraSelecionadaID);
                if (sqlite3_step(stmtVal) == SQLITE_ROW)
                {
                    valorServico = (float)sqlite3_column_double(stmtVal, 0);
                    encontrouValor = true;
                }
                sqlite3_finalize(stmtVal);
            }

            if (!encontrouValor || valorServico <= 0.0f)
            {
                valorServico = 20.0f;
            }

            ultimoBarbeiroCarregado = ctx.cadeiraSelecionadaID;
        }

        ImGui::Text("Serviço Principal:");
        ImGui::InputFloat("Valor Serviço (R$)##valServico", &valorServico, 5.0f, 10.0f, "%.2f");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextColored(ImVec4(0.3f, 0.7f, 0.9f, 1.0f), "📦 Adicionar Consumo à Comanda:");

        // --- 2. SELEÇÃO E LANÇAMENTO DE PRODUTOS DA COMANDA ---
        struct ItemEstoqueLocal
        {
            int id;
            std::string nome;
            float preco;
            int qtdEstoque;
            std::string tipo;
        };

        std::vector<ItemEstoqueLocal> listaProdutos;

        if (dbAtivo)
        {
            const char *sqlEstoque = "SELECT id, nome, venda, estoque, tipo FROM estoque_barbearia WHERE usuario_id = ? AND (ativo = 1 OR ativo IS NULL) ORDER BY nome ASC;";
            sqlite3_stmt *stmtEst = nullptr;

            if (sqlite3_prepare_v2(dbAtivo, sqlEstoque, -1, &stmtEst, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_int(stmtEst, 1, ctx.usuarioLogadoId);

                while (sqlite3_step(stmtEst) == SQLITE_ROW)
                {
                    ItemEstoqueLocal item;
                    item.id = sqlite3_column_int(stmtEst, 0);

                    const unsigned char *n = sqlite3_column_text(stmtEst, 1);
                    item.nome = n ? (const char *)n : "";

                    item.preco = (float)sqlite3_column_double(stmtEst, 2);
                    item.qtdEstoque = sqlite3_column_int(stmtEst, 3);

                    const unsigned char *t = sqlite3_column_text(stmtEst, 4);
                    item.tipo = t ? (const char *)t : "";

                    if (!item.nome.empty())
                    {
                        listaProdutos.push_back(item);
                    }
                }
                sqlite3_finalize(stmtEst);
            }
        }

        if (selectedProdIdx >= (int)listaProdutos.size())
            selectedProdIdx = 0;

        ImGui::Text("Selecione o Produto abaixo:");

        if (ImGui::BeginListBox("##ListaProdutosComanda", ImVec2(480, 100)))
        {
            for (int i = 0; i < (int)listaProdutos.size(); i++)
            {
                const bool is_selected = (selectedProdIdx == i);

                char itemBuf[160];
                if (listaProdutos[i].tipo != "Servico" && listaProdutos[i].qtdEstoque <= 0)
                {
                    snprintf(itemBuf, sizeof(itemBuf), "%s  (R$ %.2f  -  [ESGOTADO])",
                             listaProdutos[i].nome.c_str(),
                             listaProdutos[i].preco);
                }
                else if (listaProdutos[i].tipo == "Servico")
                {
                    snprintf(itemBuf, sizeof(itemBuf), "%s  (R$ %.2f  -  Serviço)",
                             listaProdutos[i].nome.c_str(),
                             listaProdutos[i].preco);
                }
                else
                {
                    snprintf(itemBuf, sizeof(itemBuf), "%s  (R$ %.2f  -  Est: %d)",
                             listaProdutos[i].nome.c_str(),
                             listaProdutos[i].preco,
                             listaProdutos[i].qtdEstoque);
                }

                if (ImGui::Selectable(itemBuf, is_selected))
                {
                    selectedProdIdx = i;
                }

                if (is_selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndListBox();
        }

        ImGui::Spacing();
        ImGui::Text("Quantidade:");
        ImGui::SetNextItemWidth(100.0f);
        ImGui::InputInt("##qtdProdInput", &qtdAdicionar);
        if (qtdAdicionar < 1)
            qtdAdicionar = 1;

        ImGui::SameLine();

        bool itemSemEstoque = false;
        if (!listaProdutos.empty() && selectedProdIdx < (int)listaProdutos.size())
        {
            if (listaProdutos[selectedProdIdx].tipo != "Servico" && listaProdutos[selectedProdIdx].qtdEstoque <= 0)
            {
                itemSemEstoque = true;
            }
        }

        if (itemSemEstoque)
        {
            ImGui::BeginDisabled();
        }

        if (ImGui::Button("+ Lançar na Comanda", ImVec2(170, 30)))
        {
            if (!listaProdutos.empty() && selectedProdIdx < (int)listaProdutos.size())
            {
                ItemEstoqueLocal prodSel = listaProdutos[selectedProdIdx];

                int qtdJaNaComanda = 0;
                for (const auto &item : comandaDaCadeira)
                {
                    if (item.produto_id == prodSel.id)
                    {
                        qtdJaNaComanda += item.quantidade;
                    }
                }

                if (prodSel.tipo != "Servico" && (qtdJaNaComanda + qtdAdicionar) > prodSel.qtdEstoque)
                {
                    msgErroEstoqueComanda = "Estoque insuficiente para '" + prodSel.nome + "'.\n" +
                                            "Disponível em estoque: " + std::to_string(prodSel.qtdEstoque) + " un.\n" +
                                            "Já lançados na comanda: " + std::to_string(qtdJaNaComanda) + " un.";
                    mostrarAvisoEstoqueComanda = true;
                }
                else
                {
                    bool encontrado = false;
                    for (auto &item : comandaDaCadeira)
                    {
                        if (item.produto_id == prodSel.id)
                        {
                            item.quantidade += qtdAdicionar;
                            item.subtotal = item.quantidade * item.preco_unitario;
                            encontrado = true;
                            break;
                        }
                    }

                    if (!encontrado)
                    {
                        ItemComandaLancado novo;
                        novo.produto_id = prodSel.id;
                        novo.nome = prodSel.nome;
                        novo.preco_unitario = prodSel.preco;
                        novo.quantidade = qtdAdicionar;
                        novo.subtotal = qtdAdicionar * prodSel.preco;
                        comandaDaCadeira.push_back(novo);
                    }

                    qtdAdicionar = 1;
                }
            }
        }

        if (itemSemEstoque)
        {
            ImGui::EndDisabled();
        }

        // --- 3. TABELA DE HISTÓRICO DE CONSUMO ---
        ImGui::Spacing();
        ImGui::TextDisabled("Itens Consumidos nesta Comanda:");

        float totalProdutosConsumidos = 0.0f;
        if (ImGui::BeginTable("TabelaComandaItens", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg, ImVec2(0, 120)))
        {
            ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Qtd", ImGuiTableColumnFlags_WidthFixed, 40.0f);
            ImGui::TableSetupColumn("Unit.", ImGuiTableColumnFlags_WidthFixed, 70.0f);
            ImGui::TableSetupColumn("Subtotal", ImGuiTableColumnFlags_WidthFixed, 80.0f);
            ImGui::TableSetupColumn("Ação", ImGuiTableColumnFlags_WidthFixed, 45.0f);
            ImGui::TableHeadersRow();

            for (size_t i = 0; i < comandaDaCadeira.size(); i++)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%s", comandaDaCadeira[i].nome.c_str());

                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%d", comandaDaCadeira[i].quantidade);

                ImGui::TableSetColumnIndex(2);
                ImGui::Text("R$ %.2f", comandaDaCadeira[i].preco_unitario);

                ImGui::TableSetColumnIndex(3);
                ImGui::Text("R$ %.2f", comandaDaCadeira[i].subtotal);

                ImGui::TableSetColumnIndex(4);
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Button("X", ImVec2(35, 20)))
                {
                    comandaDaCadeira.erase(comandaDaCadeira.begin() + i);
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();

                totalProdutosConsumidos += comandaDaCadeira[i].subtotal;
            }
            ImGui::EndTable();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // --- 4. FORMA DE PAGAMENTO E CÁLCULO DINÂMICO ---
        ImGui::TextColored(ImVec4(0.9f, 0.9f, 0.9f, 1.0f), "💳 Forma de Pagamento:");
        static int formaPagamento = 0; // 0: Pix, 1: Cartão, 2: Dinheiro
        static float valorPagoDinheiro = 0.0f;

        ImGui::RadioButton("📱 Pix", &formaPagamento, 0);
        ImGui::SameLine();
        ImGui::RadioButton("💳 Cartão", &formaPagamento, 1);
        ImGui::SameLine();
        ImGui::RadioButton("💵 Dinheiro", &formaPagamento, 2);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        float valorTotalFinal = valorServico + totalProdutosConsumidos;

        ImGui::TextColored(ImVec4(0.9f, 0.9f, 0.2f, 1.0f), "VALOR TOTAL DA COMANDA: R$ %.2f", valorTotalFinal);
        ImGui::Spacing();

        if (formaPagamento == 2)
        {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.12f, 0.12f, 0.14f, 1.0f));
            ImGui::BeginChild("PainelDinheiro", ImVec2(0, 80), true, ImGuiWindowFlags_NoScrollbar);

            ImGui::Text("Valor Recebido em Dinheiro:");
            ImGui::SetNextItemWidth(150.0f);

            if (valorPagoDinheiro < valorTotalFinal && valorPagoDinheiro == 0.0f)
            {
                valorPagoDinheiro = valorTotalFinal;
            }

            ImGui::InputFloat("##valorPagoInput", &valorPagoDinheiro, 5.0f, 10.0f, "%.2f");

            float troco = valorPagoDinheiro - valorTotalFinal;
            if (troco >= 0.0f)
            {
                ImGui::TextColored(ImVec4(0.2f, 0.9f, 0.3f, 1.0f), "💵 TROCO A DEVOLVER: R$ %.2f", troco);
            }
            else
            {
                ImGui::TextColored(ImVec4(0.9f, 0.2f, 0.2f, 1.0f), "⚠️ Valor insuficiente! Faltam R$ %.2f", -troco);
            }

            ImGui::EndChild();
            ImGui::PopStyleColor();
        }
        else if (formaPagamento == 1)
        {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.1f, 0.15f, 0.2f, 1.0f));
            ImGui::BeginChild("PainelCartao", ImVec2(0, 65), true, ImGuiWindowFlags_NoScrollbar);

            ImGui::TextColored(ImVec4(0.4f, 0.8f, 1.0f, 1.0f), "💳 INSTRUÇÃO DE COBRANÇA:");
            ImGui::Text("Insira ou passe o cartão na maquininha no valor de:");
            ImGui::TextColored(ImVec4(0.2f, 0.9f, 0.3f, 1.0f), "R$ %.2f", valorTotalFinal);

            ImGui::EndChild();
            ImGui::PopStyleColor();
        }
        else if (formaPagamento == 0)
        {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.15f, 0.12f, 0.2f, 1.0f));
            ImGui::BeginChild("PainelPix", ImVec2(0, 65), true, ImGuiWindowFlags_NoScrollbar);

            ImGui::TextColored(ImVec4(0.8f, 0.4f, 1.0f, 1.0f), "📱 COBRANÇA VIA PIX:");
            ImGui::Text("Valor a solicitar ao cliente: R$ %.2f", valorTotalFinal);
            ImGui::TextDisabled("(O QR Code para leitura será exibido ao clicar em Finalizar)");

            ImGui::EndChild();
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();

        // --- 5. AÇÕES DE FINALIZAÇÃO ---
        bool pagamentoValido = (formaPagamento != 2) || (valorPagoDinheiro >= valorTotalFinal);

        if (!pagamentoValido)
        {
            ImGui::BeginDisabled();
        }

        if (ImGui::Button("✅ Confirmar e Finalizar", ImVec2(200, 36)))
        {
            if (dbAtivo && ctx.usuarioLogadoId > 0)
            {
                // Usa diretamente o ID da conta que está logada (acabando com o vazamento da barber8000)
                int donoEstabId = ctx.usuarioLogadoId;

                // 2. Busca dados do cliente agendado HOJE (filtrado pelo dono da conta E pela cadeira)
                std::string nomeClienteComanda = "Encaixe Rapido";
                std::string observacaoServico = "Corte / Atendimento Rapido";
                int agendamentoIdConcluir = -1;

                std::string sqlBuscaCliente =
                    "SELECT id, cliente_nome, servico FROM agendamentos "
                    "WHERE usuario_id = ? AND barbeiro_id = ? AND substr(data_hora, 1, 10) <= date('now', 'localtime') "
                    "ORDER BY data_hora ASC LIMIT 1;";
                sqlite3_stmt *stmtBusca = nullptr;
                if (sqlite3_prepare_v2(dbAtivo, sqlBuscaCliente.c_str(), -1, &stmtBusca, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmtBusca, 1, donoEstabId);
                    sqlite3_bind_int(stmtBusca, 2, ctx.cadeiraSelecionadaID);
                    if (sqlite3_step(stmtBusca) == SQLITE_ROW)
                    {
                        agendamentoIdConcluir = sqlite3_column_int(stmtBusca, 0);
                        const unsigned char *valNome = sqlite3_column_text(stmtBusca, 1);
                        const unsigned char *valObs = sqlite3_column_text(stmtBusca, 2);
                        if (valNome && strlen((const char *)valNome) > 0)
                            nomeClienteComanda = reinterpret_cast<const char *>(valNome);
                        if (valObs && strlen((const char *)valObs) > 0)
                            observacaoServico = reinterpret_cast<const char *>(valObs);
                    }
                    sqlite3_finalize(stmtBusca);
                }

                // Captura um timestamp unico para toda a comanda
                std::string timestampComanda = "";
                sqlite3_stmt *stmtTime = nullptr;
                if (sqlite3_prepare_v2(dbAtivo, "SELECT datetime('now', 'localtime');", -1, &stmtTime, nullptr) == SQLITE_OK)
                {
                    if (sqlite3_step(stmtTime) == SQLITE_ROW)
                    {
                        const unsigned char *t = sqlite3_column_text(stmtTime, 0);
                        if (t)
                            timestampComanda = reinterpret_cast<const char *>(t);
                    }
                    sqlite3_finalize(stmtTime);
                }
                if (valorServico > 0.0f)
                {
                    std::string sqlFatServ =
                        "INSERT INTO faturamento_historico (usuario_id, barbeiro_id, cliente, servico, valor, data, tipo) "
                        "VALUES (?, ?, ?, ?, ?, ?, 'Servico');";
                    sqlite3_stmt *stmtFatServ = nullptr;
                    if (sqlite3_prepare_v2(dbAtivo, sqlFatServ.c_str(), -1, &stmtFatServ, nullptr) == SQLITE_OK)
                    {
                        sqlite3_bind_int(stmtFatServ, 1, donoEstabId);
                        sqlite3_bind_int(stmtFatServ, 2, ctx.cadeiraSelecionadaID);
                        sqlite3_bind_text(stmtFatServ, 3, nomeClienteComanda.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_text(stmtFatServ, 4, observacaoServico.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_double(stmtFatServ, 5, (double)valorServico);
                        sqlite3_bind_text(stmtFatServ, 6, timestampComanda.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_step(stmtFatServ);
                        sqlite3_finalize(stmtFatServ);
                    }
                }

                // 4. Registra cada CONSUMIVEL/PRODUTO da comanda vinculado ao MESMO cliente e timestamp
                for (const auto &item : comandaDaCadeira)
                {
                    if (item.produto_id > 0)
                    {
                        double precoCusto = 0.0;
                        double precoVenda = 0.0;
                        std::string tipoItemStr = "Produto";

                        std::string sqlPreco = "SELECT custo, venda, COALESCE(tipo, 'Produto') FROM estoque_barbearia WHERE id = ?;";
                        sqlite3_stmt *stmtP = nullptr;
                        if (sqlite3_prepare_v2(dbAtivo, sqlPreco.c_str(), -1, &stmtP, nullptr) == SQLITE_OK)
                        {
                            sqlite3_bind_int(stmtP, 1, item.produto_id);
                            if (sqlite3_step(stmtP) == SQLITE_ROW)
                            {
                                precoCusto = sqlite3_column_double(stmtP, 0);
                                precoVenda = sqlite3_column_double(stmtP, 1);
                                const unsigned char *tp = sqlite3_column_text(stmtP, 2);
                                if (tp)
                                    tipoItemStr = reinterpret_cast<const char *>(tp);
                            }
                            sqlite3_finalize(stmtP);
                        }

                        double lucroTransacao = (precoVenda - precoCusto) * item.quantidade;

                        if (tipoItemStr != "Servico")
                        {
                            std::string sqlBaixa = "UPDATE estoque_barbearia SET estoque = MAX(0, estoque - ?) WHERE id = ? AND usuario_id = ?;";
                            sqlite3_stmt *stmtBaixa = nullptr;
                            if (sqlite3_prepare_v2(dbAtivo, sqlBaixa.c_str(), -1, &stmtBaixa, nullptr) == SQLITE_OK)
                            {
                                sqlite3_bind_int(stmtBaixa, 1, item.quantidade);
                                sqlite3_bind_int(stmtBaixa, 2, item.produto_id);
                                sqlite3_bind_int(stmtBaixa, 3, donoEstabId);
                                sqlite3_step(stmtBaixa);
                                sqlite3_finalize(stmtBaixa);
                            }

                            // Só grava em historico_vendas se for Produto/Consumível real (nunca Serviço)
                            std::string sqlHist = "INSERT INTO historico_vendas (item_id, quantidade, lucro_total, data_venda) VALUES (?, ?, ?, ?);";
                            sqlite3_stmt *stmtHist = nullptr;
                            if (sqlite3_prepare_v2(dbAtivo, sqlHist.c_str(), -1, &stmtHist, nullptr) == SQLITE_OK)
                            {
                                sqlite3_bind_int(stmtHist, 1, item.produto_id);
                                sqlite3_bind_int(stmtHist, 2, item.quantidade);
                                sqlite3_bind_double(stmtHist, 3, lucroTransacao);
                                sqlite3_bind_text(stmtHist, 4, timestampComanda.c_str(), -1, SQLITE_TRANSIENT);
                                sqlite3_step(stmtHist);
                                sqlite3_finalize(stmtHist);
                            }
                        }

                        std::string prefixo = (tipoItemStr == "Servico") ? "" : "[Produto] ";
                        std::string descItem = prefixo + item.nome + " (" + std::to_string(item.quantidade) + "x)";
                        const char *tipoGravacao = (tipoItemStr == "Servico") ? "Servico" : "Produto";

                        std::string sqlFatProd =
                            "INSERT INTO faturamento_historico (usuario_id, barbeiro_id, cliente, servico, valor, data, tipo) "
                            "VALUES (?, ?, ?, ?, ?, ?, ?);";
                        sqlite3_stmt *stmtFatProd = nullptr;
                        if (sqlite3_prepare_v2(dbAtivo, sqlFatProd.c_str(), -1, &stmtFatProd, nullptr) == SQLITE_OK)
                        {
                            sqlite3_bind_int(stmtFatProd, 1, donoEstabId);
                            sqlite3_bind_int(stmtFatProd, 2, ctx.cadeiraSelecionadaID);
                            sqlite3_bind_text(stmtFatProd, 3, nomeClienteComanda.c_str(), -1, SQLITE_TRANSIENT);
                            sqlite3_bind_text(stmtFatProd, 4, descItem.c_str(), -1, SQLITE_TRANSIENT);
                            sqlite3_bind_double(stmtFatProd, 5, (double)item.subtotal);
                            sqlite3_bind_text(stmtFatProd, 6, timestampComanda.c_str(), -1, SQLITE_TRANSIENT);
                            sqlite3_bind_text(stmtFatProd, 7, tipoGravacao, -1, SQLITE_STATIC);
                            sqlite3_step(stmtFatProd);
                            sqlite3_finalize(stmtFatProd);
                        }
                    }
                }

                // 5. Registra venda no caixa
                const char *strFormaPag = (formaPagamento == 0) ? "Pix" : (formaPagamento == 1) ? "Cartao"
                                                                                                : "Dinheiro";
                std::string sqlCaixa = "INSERT INTO vendas (barbeiro_id, valor_total, forma_pagamento, data_hora) VALUES (?, ?, ?, ?);";
                sqlite3_stmt *stmtCaixa = nullptr;
                if (sqlite3_prepare_v2(dbAtivo, sqlCaixa.c_str(), -1, &stmtCaixa, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmtCaixa, 1, ctx.cadeiraSelecionadaID);
                    sqlite3_bind_double(stmtCaixa, 2, (double)valorTotalFinal);
                    sqlite3_bind_text(stmtCaixa, 3, strFormaPag, -1, SQLITE_STATIC);
                    sqlite3_bind_text(stmtCaixa, 4, timestampComanda.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_step(stmtCaixa);
                    sqlite3_finalize(stmtCaixa);
                }

                // 6. Conclui apenas o agendamento exato que foi atendido
                if (agendamentoIdConcluir > 0)
                {
                    std::string sqlConcluirAgendamento = "DELETE FROM agendamentos WHERE id = ?;";
                    sqlite3_stmt *stmtDelAg = nullptr;
                    if (sqlite3_prepare_v2(dbAtivo, sqlConcluirAgendamento.c_str(), -1, &stmtDelAg, nullptr) == SQLITE_OK)
                    {
                        sqlite3_bind_int(stmtDelAg, 1, agendamentoIdConcluir);
                        sqlite3_step(stmtDelAg);
                        sqlite3_finalize(stmtDelAg);
                    }
                }

                // 7. Reseta status da cadeira para Livre
                std::string sqlLiberar = "UPDATE barbeiros SET status_atendimento = 'Livre' WHERE id = ?;";
                sqlite3_stmt *stmtLib = nullptr;
                if (sqlite3_prepare_v2(dbAtivo, sqlLiberar.c_str(), -1, &stmtLib, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmtLib, 1, ctx.cadeiraSelecionadaID);
                    sqlite3_step(stmtLib);
                    sqlite3_finalize(stmtLib);
                }
            }

            if (formaPagamento == 0)
            {
                ctx.modalReceberPix = true;
            }

            comandaDaCadeira.clear();
            ctx.modalFechamento = false;
            ultimoBarbeiroCarregado = -1;
            valorPagoDinheiro = 0.0f;
        }

        if (!pagamentoValido)
        {
            ImGui::EndDisabled();
        }

        ImGui::SameLine();

        if (ImGui::Button("Cancelar", ImVec2(100, 36)))
        {
            ctx.modalFechamento = false;
        }

        if (mostrarAvisoEstoqueComanda)
        {
            ImGui::OpenPopup("Aviso de Estoque##ModalComandaEstoque");
            mostrarAvisoEstoqueComanda = false;
        }

        if (ImGui::BeginPopupModal("Aviso de Estoque##ModalComandaEstoque", NULL, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "⚠️ Estoque Insuficiente!");
            ImGui::Spacing();
            ImGui::Text("%s", msgErroEstoqueComanda.c_str());
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            if (ImGui::Button("Entendido", ImVec2(130, 35)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        ImGui::End();
    }
}

// ========================== FUNÇÕES DE RENDERIZAÇÃO DE MODAIS ======================
// ===================================================================================

void RenderizarModalAdicionarCadeira(sqlite3 *db)
{
    if (ctx.modalAdicionar)
    {
        ImGui::OpenPopup("ModalAdicionarBarbeiroUnico");
        ctx.modalAdicionar = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("ModalAdicionarBarbeiroUnico", NULL, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text("Cadastrar Novo Barbeiro / Cadeira");
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::InputText("Nome do Barbeiro##inputNovoBarb", ctx.novoNomeBarbeiro, IM_ARRAYSIZE(ctx.novoNomeBarbeiro));
        ImGui::Spacing();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.6f, 0.3f, 1.0f));
        if (ImGui::Button("Salvar Cadeira##btnSalvarBarb", ImVec2(130, 30)))
        {
            if (strlen(ctx.novoNomeBarbeiro) > 0)
            {
                const char *sqlInsert = "INSERT INTO barbeiros (usuario_id, nome, ativo) VALUES (?, ?, 1);";
                sqlite3_stmt *stmt;
                if (sqlite3_prepare_v2(db, sqlInsert, -1, &stmt, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmt, 1, ctx.usuarioLogadoId);
                    sqlite3_bind_text(stmt, 2, ctx.novoNomeBarbeiro, -1, SQLITE_TRANSIENT);
                    sqlite3_step(stmt);
                    sqlite3_finalize(stmt);
                }
                memset(ctx.novoNomeBarbeiro, 0, sizeof(ctx.novoNomeBarbeiro));
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::PopStyleColor();

        ImGui::SameLine();
        if (ImGui::Button("Cancelar##btnCancelBarb", ImVec2(100, 30)))
        {
            memset(ctx.novoNomeBarbeiro, 0, sizeof(ctx.novoNomeBarbeiro));
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void RenderizarModalEditarCadeira(sqlite3 *db)
{
    if (ctx.modalEditar)
    {
        ImGui::OpenPopup("ModalEditarBarbeiroUnico");
        ctx.modalEditar = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("ModalEditarBarbeiroUnico", NULL, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text("Editar Nome do Barbeiro (ID: %d)", ctx.cadeiraSelecionadaID);
        ImGui::Separator();
        ImGui::InputText("Novo Nome##inputEditBarb", ctx.editNomeBarbeiro, IM_ARRAYSIZE(ctx.editNomeBarbeiro));
        ImGui::Spacing();

        if (ImGui::Button("Atualizar Nome##btnUpdateBarb", ImVec2(130, 30)))
        {
            if (strlen(ctx.editNomeBarbeiro) > 0)
            {
                const char *sqlUpdate = "UPDATE barbeiros SET nome = ? WHERE id = ?;";
                sqlite3_stmt *stmt;
                if (sqlite3_prepare_v2(db, sqlUpdate, -1, &stmt, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_text(stmt, 1, ctx.editNomeBarbeiro, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_int(stmt, 2, ctx.cadeiraSelecionadaID);
                    sqlite3_step(stmt);
                    sqlite3_finalize(stmt);
                }
                memset(ctx.editNomeBarbeiro, 0, sizeof(ctx.editNomeBarbeiro));
                ImGui::CloseCurrentPopup();
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancelar##btnCancelEdit", ImVec2(100, 30)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

static void GarantirTabelaCatalogoServicos(sqlite3 *db, int usuarioId)
{
    if (!db)
        return;
    const char *sqlCreate =
        "CREATE TABLE IF NOT EXISTS catalogo_servicos ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "usuario_id INTEGER NOT NULL, "
        "nome TEXT NOT NULL, "
        "valor REAL NOT NULL DEFAULT 0.0);";
    sqlite3_exec(db, sqlCreate, nullptr, nullptr, nullptr);

    // Se o estabelecimento ainda nao tem nenhum servico cadastrado, cria 4 padroes
    sqlite3_stmt *stmtCheck = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM catalogo_servicos WHERE usuario_id = ?;", -1, &stmtCheck, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmtCheck, 1, usuarioId);
        int total = 0;
        if (sqlite3_step(stmtCheck) == SQLITE_ROW)
            total = sqlite3_column_int(stmtCheck, 0);
        sqlite3_finalize(stmtCheck);

        if (total == 0)
        {
            const char *sqlSeed =
                "INSERT INTO catalogo_servicos (usuario_id, nome, valor) VALUES "
                "(?, 'Corte', 35.00), "
                "(?, 'Barba', 20.00), "
                "(?, 'Corte + Barba', 45.00), "
                "(?, 'Sobrancelha', 10.00);";
            sqlite3_stmt *stmtSeed = nullptr;
            if (sqlite3_prepare_v2(db, sqlSeed, -1, &stmtSeed, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_int(stmtSeed, 1, usuarioId);
                sqlite3_bind_int(stmtSeed, 2, usuarioId);
                sqlite3_bind_int(stmtSeed, 3, usuarioId);
                sqlite3_bind_int(stmtSeed, 4, usuarioId);
                sqlite3_step(stmtSeed);
                sqlite3_finalize(stmtSeed);
            }
        }
    }
}

static std::vector<ServicoCatalogoItem> CarregarCatalogoServicos(sqlite3 *db, int usuarioId)
{
    std::vector<ServicoCatalogoItem> lista;
    if (!db)
        return lista;
    GarantirTabelaCatalogoServicos(db, usuarioId);

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT id, nome, valor FROM catalogo_servicos WHERE usuario_id = ? ORDER BY id ASC;", -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, usuarioId);
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            ServicoCatalogoItem item;
            item.id = sqlite3_column_int(stmt, 0);
            const char *txt = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
            item.nome = txt ? txt : "";
            item.valor = sqlite3_column_double(stmt, 2);
            lista.push_back(item);
        }
        sqlite3_finalize(stmt);
    }
    return lista;
}

static void RenderizarModalCatalogoServicos(sqlite3 *db, int usuarioId)
{
    if (g_abrirModalCatalogoServicos)
    {
        ImGui::OpenPopup("Configurar Botões de Serviço###ModalCatalogoServicos");
        g_abrirModalCatalogoServicos = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.0f, 0.0f), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("Configurar Botões de Serviço###ModalCatalogoServicos", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        static char novoNome[100] = "";
        static float novoValor = 0.0f;
        static int idEditando = -1;

        ImGui::TextColored(ImVec4(0.4f, 0.85f, 1.0f, 1.0f), "Cadastre os serviços fixos do seu estabelecimento");
        ImGui::TextDisabled("Esses botões aparecem no atendimento e padronizam seus relatórios.");
        ImGui::Separator();

        ImGui::Text("Nome do Serviço:");
        ImGui::SetNextItemWidth(240.0f);
        ImGui::InputTextWithHint("##cat_nome", "Ex: Corte Degradê / Escova", novoNome, sizeof(novoNome));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100.0f);
        ImGui::InputFloat("##cat_val", &novoValor, 0.0f, 0.0f, "R$ %.2f");
        ImGui::SameLine();

        bool podeSalvar = (strlen(novoNome) > 0 && novoValor >= 0.0f);
        if (!podeSalvar)
            ImGui::BeginDisabled();

        if (ImGui::Button(idEditando == -1 ? "Adicionar" : "Salvar", ImVec2(90.0f, 0.0f)))
        {
            if (idEditando == -1)
            {
                sqlite3_stmt *stmt = nullptr;
                if (sqlite3_prepare_v2(db, "INSERT INTO catalogo_servicos (usuario_id, nome, valor) VALUES (?, ?, ?);", -1, &stmt, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmt, 1, usuarioId);
                    sqlite3_bind_text(stmt, 2, novoNome, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_double(stmt, 3, (double)novoValor);
                    sqlite3_step(stmt);
                    sqlite3_finalize(stmt);
                }
            }
            else
            {
                sqlite3_stmt *stmt = nullptr;
                if (sqlite3_prepare_v2(db, "UPDATE catalogo_servicos SET nome = ?, valor = ? WHERE id = ? AND usuario_id = ?;", -1, &stmt, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_text(stmt, 1, novoNome, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_double(stmt, 2, (double)novoValor);
                    sqlite3_bind_int(stmt, 3, idEditando);
                    sqlite3_bind_int(stmt, 4, usuarioId);
                    sqlite3_step(stmt);
                    sqlite3_finalize(stmt);
                }
                idEditando = -1;
            }
            memset(novoNome, 0, sizeof(novoNome));
            novoValor = 0.0f;
        }
        if (!podeSalvar)
            ImGui::EndDisabled();

        if (idEditando != -1)
        {
            ImGui::SameLine();
            if (ImGui::SmallButton("Cancelar Edição"))
            {
                idEditando = -1;
                memset(novoNome, 0, sizeof(novoNome));
                novoValor = 0.0f;
            }
        }

        ImGui::Spacing();
        auto itens = CarregarCatalogoServicos(db, usuarioId);

        if (ImGui::BeginTable("TabelaCatalogoServicos", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 210.0f)))
        {
            ImGui::TableSetupColumn("Serviço / Botão");
            ImGui::TableSetupColumn("Preço Padrão", ImGuiTableColumnFlags_WidthFixed, 95.0f);
            ImGui::TableSetupColumn("Ações", ImGuiTableColumnFlags_WidthFixed, 115.0f);
            ImGui::TableHeadersRow();

            for (const auto &it : itens)
            {
                ImGui::PushID(it.id);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%s", it.nome.c_str());

                ImGui::TableSetColumnIndex(1);
                ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.5f, 1.0f), "R$ %.2f", it.valor);

                ImGui::TableSetColumnIndex(2);
                if (ImGui::SmallButton("Editar"))
                {
                    idEditando = it.id;
                    snprintf(novoNome, sizeof(novoNome), "%s", it.nome.c_str());
                    novoValor = (float)it.valor;
                }
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.22f, 0.22f, 0.85f));
                if (ImGui::SmallButton("Excluir"))
                {
                    sqlite3_stmt *stmtDel = nullptr;
                    if (sqlite3_prepare_v2(db, "DELETE FROM catalogo_servicos WHERE id = ? AND usuario_id = ?;", -1, &stmtDel, nullptr) == SQLITE_OK)
                    {
                        sqlite3_bind_int(stmtDel, 1, it.id);
                        sqlite3_bind_int(stmtDel, 2, usuarioId);
                        sqlite3_step(stmtDel);
                        sqlite3_finalize(stmtDel);
                    }
                    if (idEditando == it.id)
                    {
                        idEditando = -1;
                        memset(novoNome, 0, sizeof(novoNome));
                        novoValor = 0.0f;
                    }
                }
                ImGui::PopStyleColor();
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        ImGui::Spacing();
        if (ImGui::Button("Concluir", ImVec2(-1.0f, 32.0f)))
        {
            idEditando = -1;
            memset(novoNome, 0, sizeof(novoNome));
            novoValor = 0.0f;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

static void RenderizarBotoesRapidosServico(sqlite3 *db, int usuarioId, char *bufServico, size_t tamBuf, float *valorServico)
{
    auto servicos = CarregarCatalogoServicos(db, usuarioId);

    // 1. Título curto e direto (não encosta nos botões em janelas estreitas)
    ImGui::Text("Serviços Rápidos:");

    // 2. Cálculo exato para alinhar "Limpar" e "Editar Botões" na borda direita sem sobrepor
    float largLimpar = ImGui::CalcTextSize("Limpar").x + 16.0f;
    float largEditar = ImGui::CalcTextSize("Editar Botões").x + 16.0f;
    float espaco = ImGui::GetStyle().ItemSpacing.x;
    float posDireita = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - (largLimpar + largEditar + espaco);

    if (posDireita > ImGui::GetCursorPosX() + ImGui::CalcTextSize("Serviços Rápidos:").x + 10.0f)
    {
        ImGui::SameLine(posDireita);
    }

    if (ImGui::SmallButton("Limpar"))
    {
        bufServico[0] = '\0';
        if (valorServico)
            *valorServico = 0.0f;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Zerar serviços e valor selecionados");

    ImGui::SameLine();
    if (ImGui::SmallButton("Editar Botões"))
    {
        g_abrirModalCatalogoServicos = true;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Adicionar, alterar preços ou remover botões fixos");

    // Quebra a string atual pelo separador " + " para saber quais servicos estao ativos
    auto extrairListaAtual = [](const char *texto) -> std::vector<std::string>
    {
        std::vector<std::string> lista;
        std::string s(texto);
        if (s.empty())
            return lista;
        size_t pos = 0;
        while ((pos = s.find(" + ")) != std::string::npos)
        {
            std::string parte = s.substr(0, pos);
            if (!parte.empty())
                lista.push_back(parte);
            s.erase(0, pos + 3);
        }
        if (!s.empty())
            lista.push_back(s);
        return lista;
    };

    std::vector<std::string> selecionados = extrairListaAtual(bufServico);

    float larguraMax = ImGui::GetContentRegionAvail().x;
    float larguraAtual = 0.0f;

    for (size_t i = 0; i < servicos.size(); i++)
    {
        // Verifica se este servico ja esta na lista selecionada
        auto itSel = std::find(selecionados.begin(), selecionados.end(), servicos[i].nome);
        bool ativo = (itSel != selecionados.end());

        char labelBtn[128];
        snprintf(labelBtn, sizeof(labelBtn), "%s%s (R$%.0f)##cat_%d",
                 ativo ? "[x] " : "", servicos[i].nome.c_str(), servicos[i].valor, servicos[i].id);

        float larguraBtn = ImGui::CalcTextSize(servicos[i].nome.c_str()).x + (ativo ? 80.0f : 58.0f);
        if (i > 0 && (larguraAtual + larguraBtn) < larguraMax)
        {
            ImGui::SameLine();
        }
        else
        {
            larguraAtual = 0.0f;
        }

        if (ativo)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.58f, 0.78f, 1.0f));

        if (ImGui::Button(labelBtn))
        {
            if (ativo)
            {
                // Remove o servico e subtrai o valor dele
                selecionados.erase(itSel);
                if (valorServico)
                {
                    *valorServico -= (float)servicos[i].valor;
                    if (*valorServico < 0.0f)
                        *valorServico = 0.0f;
                }
            }
            else
            {
                // Se não tinha nenhum serviço marcado antes, zera o valor inicial
                if (selecionados.empty() && valorServico)
                {
                    *valorServico = 0.0f;
                }

                // Adiciona o servico e soma o valor dele
                selecionados.push_back(servicos[i].nome);
                if (valorServico)
                {
                    *valorServico += (float)servicos[i].valor;
                }
            }

            // Reconstroi o texto separado por " + "
            std::string novoTexto;
            for (size_t k = 0; k < selecionados.size(); k++)
            {
                if (k > 0)
                    novoTexto += " + ";
                novoTexto += selecionados[k];
            }
            snprintf(bufServico, tamBuf, "%s", novoTexto.c_str());
        }

        if (ativo)
            ImGui::PopStyleColor();

        larguraAtual += larguraBtn + ImGui::GetStyle().ItemSpacing.x;
    }

    RenderizarModalCatalogoServicos(db, usuarioId);
}

void RenderizarModalEncaixeRapido(sqlite3 *db)
{
    if (ctx.modalEncaixe)
    {
        ImGui::OpenPopup("Registrar Encaixe Rápido###ModalEncaixeRapidoUnico");
        ctx.modalEncaixe = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(420.0f, 0.0f), ImGuiCond_Appearing);

    // Estilização do Modal para seguir o tema translúcido/escuro dos cards
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 10.0f));

    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.14f, 0.16f, 0.19f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, ImVec4(0.18f, 0.22f, 0.27f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.28f, 0.65f, 0.45f, 0.65f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.22f, 0.25f, 0.29f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.27f, 0.30f, 0.35f, 1.00f));

    if (ImGui::BeginPopupModal("Registrar Encaixe Rápido###ModalEncaixeRapidoUnico", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        ImGui::TextColored(ImVec4(0.75f, 0.85f, 0.80f, 1.0f), "Atendimento de Balcão (Sem Agendamento Prévio)");
        ImGui::Separator();

        bool bloqueadoPorHorarioProximo = false;

        if (ctx.cadeiraSelecionadaParaEncaixe != -1)
        {
            std::string proxAge = buscarProximoAgendamento(db, ctx.cadeiraSelecionadaParaEncaixe, "");
            if (!proxAge.empty() && proxAge != "Nenhum agendamento próximo")
            {
                std::string sqlChecarMinutos =
                    "SELECT (julianday(data_hora) - julianday('now', 'localtime')) * 24 * 60 AS minutos_restantes "
                    "FROM agendamentos "
                    "WHERE usuario_id = ? AND barbeiro_id = ? AND date(data_hora) = date('now', 'localtime') "
                    "ORDER BY data_hora ASC LIMIT 1;";

                sqlite3_stmt *stmtMin = nullptr;
                if (sqlite3_prepare_v2(db, sqlChecarMinutos.c_str(), -1, &stmtMin, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmtMin, 1, ctx.usuarioLogadoId);
                    sqlite3_bind_int(stmtMin, 2, ctx.cadeiraSelecionadaParaEncaixe);
                    if (sqlite3_step(stmtMin) == SQLITE_ROW)
                    {
                        double minutosRestantes = sqlite3_column_double(stmtMin, 0);

                        if (minutosRestantes >= -5.0 && minutosRestantes <= 10.0)
                        {
                            bloqueadoPorHorarioProximo = true;
                        }
                    }
                    sqlite3_finalize(stmtMin);
                }

                // Bloco visual de alerta ou bloqueio
                ImVec4 corAlerta = bloqueadoPorHorarioProximo
                                       ? ImVec4(0.45f, 0.15f, 0.15f, 0.55f)
                                       : ImVec4(0.45f, 0.35f, 0.10f, 0.45f);

                ImGui::PushStyleColor(ImGuiCol_ChildBg, corAlerta);
                ImGui::BeginChild("AvisoAgendamentoEncaixe", ImVec2(-1.0f, 68.0f), true);

                if (bloqueadoPorHorarioProximo)
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "ENCAIXE BLOQUEADO: Agendamento em menos de 10 min!");
                    ImGui::TextWrapped("Próximo: %s", proxAge.c_str());
                }
                else
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.80f, 0.20f, 1.0f), "Atenção: Existe agendamento próximo");
                    ImGui::TextWrapped("Próximo: %s (verifique o tempo de corte)", proxAge.c_str());
                }

                ImGui::EndChild();
                ImGui::PopStyleColor();
            }
        }

        // Campos padronizados e centralizados (label acima do input)
        ImGui::Text("Nome do Cliente *");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##enc_cliente", "Ex: Carlos Silva", ctx.nomeClienteEncaixe, sizeof(ctx.nomeClienteEncaixe));

        RenderizarBotoesRapidosServico(db, ctx.usuarioLogadoId, ctx.servicoEncaixe, sizeof(ctx.servicoEncaixe), &ctx.valorEncaixe);

        ImGui::Text("Serviço Selecionado (ou digite avulso)");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##enc_servico", "Clique acima ou digite aqui...", ctx.servicoEncaixe, sizeof(ctx.servicoEncaixe));

        ImGui::Text("Valor (R$)");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputFloat("##enc_valor", &ctx.valorEncaixe, 5.0f, 10.0f, "%.2f");

        bool nomeValido = (strlen(ctx.nomeClienteEncaixe) > 0);
        bool podeConfirmar = nomeValido && !bloqueadoPorHorarioProximo;

        // Mensagem de validação discreta sem quebrar o alinhamento dos botões
        if (!nomeValido && !bloqueadoPorHorarioProximo)
        {
            ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.45f, 1.0f), "* Informe o nome do cliente para liberar.");
        }
        else
        {
            ImGui::Spacing();
        }

        ImGui::Separator();

        // Cálculo de largura simétrica para os dois botões (50% / 50%)
        float larguraDisponivel = ImGui::GetContentRegionAvail().x;
        float espacamento = ImGui::GetStyle().ItemSpacing.x;
        float larguraBotao = (larguraDisponivel - espacamento) * 0.5f;
        float alturaBotao = 34.0f;

        if (!podeConfirmar)
        {
            ImGui::BeginDisabled();
        }

        // Botão Confirmar (Verde padrão dos cards)
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.32f, 0.65f, 0.42f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.38f, 0.75f, 0.49f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.26f, 0.55f, 0.35f, 1.00f));

        if (ImGui::Button("Confirmar Encaixe", ImVec2(larguraBotao, alturaBotao)))
        {
            if (ctx.cadeiraSelecionadaParaEncaixe != -1 && podeConfirmar)
            {
                alternarStatusAtendimento(db, ctx.cadeiraSelecionadaParaEncaixe);

                const char *sqlAgendamento = "INSERT INTO agendamentos (usuario_id, barbeiro_id, cliente_nome, servico, valor, data_hora) VALUES (?, ?, ?, ?, ?, datetime('now', 'localtime'));";
                sqlite3_stmt *stmtAg;
                if (sqlite3_prepare_v2(db, sqlAgendamento, -1, &stmtAg, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmtAg, 1, ctx.usuarioLogadoId);
                    sqlite3_bind_int(stmtAg, 2, ctx.cadeiraSelecionadaParaEncaixe);
                    sqlite3_bind_text(stmtAg, 3, ctx.nomeClienteEncaixe, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(stmtAg, 4, ctx.servicoEncaixe, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_double(stmtAg, 5, (double)ctx.valorEncaixe);
                    sqlite3_step(stmtAg);
                    sqlite3_finalize(stmtAg);
                }

                memset(ctx.nomeClienteEncaixe, 0, sizeof(ctx.nomeClienteEncaixe));
                memset(ctx.servicoEncaixe, 0, sizeof(ctx.servicoEncaixe));
                ctx.valorEncaixe = 0.0f;
                ctx.cadeiraSelecionadaParaEncaixe = -1;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::PopStyleColor(3);

        if (!podeConfirmar)
        {
            ImGui::EndDisabled();
        }

        ImGui::SameLine();

        // Botão Cancelar (Neutro/Escuro para não competir com o Confirmar)
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.35f, 0.38f, 0.42f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.65f, 0.28f, 0.28f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.55f, 0.22f, 0.22f, 1.00f));

        if (ImGui::Button("Cancelar##enc", ImVec2(larguraBotao, alturaBotao)))
        {
            ctx.cadeiraSelecionadaParaEncaixe = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(3);

        ImGui::EndPopup();
    }

    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(4);
}

void RenderizarModalExcluirCadeira(sqlite3 *db)
{
    if (ctx.modalExcluir)
    {
        ImGui::OpenPopup("ModalExcluirBarbeiroUnico");
        ctx.modalExcluir = false;
    }

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("ModalExcluirBarbeiroUnico", NULL, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Seguranca: Confirmar Exclusao");
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Text("Deseja mesmo excluir a Cadeira ID: %d?", ctx.cadeiraSelecionadaID);
        ImGui::Spacing();

        // --- BUFFER DE SINALIZACAO DE IMPACTO NO BANCO ---
        static char bufferAvisoExclusao[320] = "";
        snprintf(bufferAvisoExclusao, sizeof(bufferAvisoExclusao),
                 "ATENCAO: Ao excluir a Cadeira ID %d, todos os agendamentos e TODO o historico "
                 "de lucro/faturamento vinculados a ela serao apagados PERMANENTEMENTE do banco de dados!",
                 ctx.cadeiraSelecionadaID);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.45f, 0.08f, 0.08f, 0.55f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.95f, 0.30f, 0.30f, 0.85f));
        ImGui::BeginChild("##BufferAvisoExclusao", ImVec2(390.0f, 78.0f), true);
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "ALERTA DE EXCLUSAO DEFINITIVA:");
        ImGui::TextWrapped("%s", bufferAvisoExclusao);
        ImGui::EndChild();
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::Text("Insira a senha da sua conta CRM para confirmar:");

        ImGui::SetNextItemWidth(390.0f);
        ImGui::InputText("##inputDelPass", ctx.senhaExclusao, IM_ARRAYSIZE(ctx.senhaExclusao), ImGuiInputTextFlags_Password);

        if (!ctx.erroSenhaExclusao.empty())
        {
            ImGui::TextColored(ImVec4(1.0f, 0.25f, 0.25f, 1.0f), "%s", ctx.erroSenhaExclusao.c_str());
        }

        ImGui::Spacing();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.18f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.90f, 0.22f, 0.22f, 1.0f));
        if (ImGui::Button("Confirmar Exclusao##btnConfirmDel", ImVec2(170, 32)))
        {
            if (strlen(ctx.senhaExclusao) > 0)
            {
                std::string sqlValida = "SELECT COUNT(*) FROM usuarios WHERE senha = ?;";
                sqlite3_stmt *stmtValida = nullptr;
                bool senhaCorreta = false;

                if (sqlite3_prepare_v2(db, sqlValida.c_str(), -1, &stmtValida, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_text(stmtValida, 1, ctx.senhaExclusao, -1, SQLITE_TRANSIENT);
                    if (sqlite3_step(stmtValida) == SQLITE_ROW)
                    {
                        if (sqlite3_column_int(stmtValida, 0) > 0)
                            senhaCorreta = true;
                    }
                    sqlite3_finalize(stmtValida);
                }

                if (senhaCorreta)
                {
                    char *erro = nullptr;
                    std::string idStr = std::to_string(ctx.cadeiraSelecionadaID);

                    // Transacao segura: apaga lucro, agendamentos e a cadeira juntos
                    sqlite3_exec(db, "BEGIN TRANSACTION;", nullptr, nullptr, &erro);

                    std::string sqlDelFat = "DELETE FROM faturamento_historico WHERE barbeiro_id = " + idStr + ";";
                    sqlite3_exec(db, sqlDelFat.c_str(), nullptr, nullptr, &erro);

                    std::string sqlDelAgend = "DELETE FROM agendamentos WHERE barbeiro_id = " + idStr + ";";
                    sqlite3_exec(db, sqlDelAgend.c_str(), nullptr, nullptr, &erro);

                    std::string sqlDelBarb = "DELETE FROM barbeiros WHERE id = " + idStr + ";";
                    sqlite3_exec(db, sqlDelBarb.c_str(), nullptr, nullptr, &erro);

                    sqlite3_exec(db, "COMMIT;", nullptr, nullptr, &erro);

                    memset(ctx.senhaExclusao, 0, sizeof(ctx.senhaExclusao));
                    ctx.erroSenhaExclusao.clear();
                    ImGui::CloseCurrentPopup();
                }
                else
                {
                    ctx.erroSenhaExclusao = "Senha incorreta!";
                }
            }
            else
            {
                ctx.erroSenhaExclusao = "Digite a senha!";
            }
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (ImGui::Button("Cancelar##btnCancelDel", ImVec2(110, 32)))
        {
            memset(ctx.senhaExclusao, 0, sizeof(ctx.senhaExclusao));
            ctx.erroSenhaExclusao.clear();
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void RenderizarModalGerenciarCadeira(sqlite3 *db)
{
    if (ctx.modalGerenciar)
    {
        ImGui::OpenPopup("ModalGerenciarCadeiraUnico");
        ctx.modalGerenciar = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(900, 710), ImGuiCond_Appearing); // Espaço ideal para respirar

    if (ImGui::BeginPopupModal("ModalGerenciarCadeiraUnico", NULL, ImGuiWindowFlags_None))
    {
        time_t agora = time(0);
        tm *ltm = localtime(&agora);

        char bufferDataHoje[11];
        sprintf(bufferDataHoje, "%04d-%02d-%02d", 1900 + ltm->tm_year, 1 + ltm->tm_mon, ltm->tm_mday);
        std::string dataHojeStr(bufferDataHoje);

        int diaSemanaAtual = ltm->tm_wday;
        int diasAteSegunda = (diaSemanaAtual == 0) ? 6 : (diaSemanaAtual - 1);
        time_t segundaFeiraEstaSemana = agora - (diasAteSegunda * 24 * 60 * 60);

        char diasVetorStr[7][64];
        const char *diasArr[7];
        static char datasPuras[7][11];
        const char *nomesDiasSemana[] = {"Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "Sáb"};

        for (int i = 0; i < 7; i++)
        {
            time_t diaDaSemana = segundaFeiraEstaSemana + (i * 24 * 60 * 60);
            tm *ltmDia = localtime(&diaDaSemana);
            sprintf(datasPuras[i], "%04d-%02d-%02d", 1900 + ltmDia->tm_year, 1 + ltmDia->tm_mon, ltmDia->tm_mday);

            std::string dataStrLoop = datasPuras[i];
            int wday = ltmDia->tm_wday;
            std::string rotuloDia = dataStrLoop + " (" + nomesDiasSemana[wday] + ")";

            if (dataStrLoop < dataHojeStr)
                rotuloDia += " (X - Passado)";
            else if (dataStrLoop == dataHojeStr)
                rotuloDia += " (Hoje - Atencao!)";
            else
                rotuloDia += " (Disponivel)";

            snprintf(diasVetorStr[i], sizeof(diasVetorStr[i]), "%s", rotuloDia.c_str());
            diasArr[i] = diasVetorStr[i];
        }

        // --- BARRA SUPERIOR DE NAVEGAÇÃO ---
        if (BotaoCancelar("← Voltar / Fechar", ImVec2(160, 35)))
        {
            ctx.mostrandoHistorico = false;
            ImGui::CloseCurrentPopup();
        }

        float larguraBotaoHistorico = 220.0f;
        ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - larguraBotaoHistorico);

        if (ImGui::Button(ctx.mostrandoHistorico ? "Ver Agenda Atual##btnHist" : "Ver Histórico de Serviços##btnHist", ImVec2(larguraBotaoHistorico, 35)))
        {
            if (!ctx.mostrandoHistorico)
            {
                CarregarHistoricoCadeira(db, ctx.usuarioLogadoId, ctx.cadeiraSelecionadaID, 30);
            }
            ctx.mostrandoHistorico = !ctx.mostrandoHistorico;
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ctx.mostrandoHistorico)
        {
            // --- SEÇÃO DE HISTÓRICO REFINADA ---
            RenderizarTituloModal("Histórico de Serviços Concluídos");
            ImGui::Spacing();

            // Centralizando a barra de pesquisa/filtros do histórico
            float largDisponivel = ImGui::GetContentRegionAvail().x;
            ImGui::SetCursorPosX((largDisponivel - 450.0f) * 0.5f);

            static int opcaoPeriodo = 0;
            const char *periodos[] = {"Últimos 30 dias", "Últimos 90 dias", "Todo o Histórico"};

            ImGui::SetNextItemWidth(170.0f);
            if (ImGui::Combo("##PeriodoHist", &opcaoPeriodo, periodos, IM_ARRAYSIZE(periodos)))
            {
                int diasFiltro = 30;
                if (opcaoPeriodo == 1)
                    diasFiltro = 90;
                else if (opcaoPeriodo == 2)
                    diasFiltro = 0;
                CarregarHistoricoCadeira(db, ctx.usuarioLogadoId, ctx.cadeiraSelecionadaID, diasFiltro);
            }

            ImGui::SameLine();
            static char filtroHistorico[64] = "";
            ImGui::SetNextItemWidth(260.0f);
            ImGui::InputTextWithHint("##BuscarCliHist", "🔍 Buscar cliente ou serviço...", filtroHistorico, IM_ARRAYSIZE(filtroHistorico));
            ImGui::Spacing();

            if (ImGui::BeginTable("TabelaHistoricoCadeiraUnica", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit, ImVec2(0, 360.0f)))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Cliente", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Serviço / Obs", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Valor", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                ImGui::TableSetupColumn("Data / Hora", ImGuiTableColumnFlags_WidthFixed, 150.0f);
                ImGui::TableHeadersRow();

                for (const auto &item : listaHistoricoCadeira)
                {
                    if (filtroHistorico[0] != '\0')
                    {
                        std::string busca = filtroHistorico;
                        if (item.cliente.find(busca) == std::string::npos && item.servico.find(busca) == std::string::npos)
                        {
                            continue;
                        }
                    }

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(item.cliente.c_str());

                    ImGui::TableSetColumnIndex(1);
                    std::string servicoLimpo = item.servico;
                    size_t posTel = servicoLimpo.find(" - Tel:");
                    if (posTel != std::string::npos)
                        servicoLimpo = servicoLimpo.substr(0, posTel);
                    ImGui::TextUnformatted(servicoLimpo.c_str());

                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "R$ %.2f", item.valor);

                    ImGui::TableSetColumnIndex(3);
                    ImGui::TextDisabled("%s", item.data.c_str());
                }
                ImGui::EndTable();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // Rodapé do histórico centralizado
            ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - 620.0f) * 0.5f);
            ImGui::Text("Faturamento de Hoje:");
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.4f, 1.0f), "R$ %.2f", faturamentoDiarioCadeira);
            ImGui::SameLine(0, 30);
            ImGui::Text("Total do Período:");
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.3f, 1.0f), "R$ %.2f", faturamentoTotalHistorico);
            ImGui::SameLine(0, 30);
            ImGui::TextDisabled("Total: %zu serviços", listaHistoricoCadeira.size());
        }
        else
        {
            // --- ABA DE AGENDA E NOVO AGENDAMENTO ---
            char tituloCadeira[128];
            snprintf(tituloCadeira, sizeof(tituloCadeira), "Agenda da Cadeira - Barbeiro ID: %d", ctx.cadeiraSelecionadaID);

            // Título Centralizado com Destaque
            float largAvail = ImGui::GetContentRegionAvail().x;
            float largTitulo = ImGui::CalcTextSize(tituloCadeira).x;
            ImGui::SetCursorPosX((largAvail - largTitulo) * 0.5f);
            ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "%s", tituloCadeira);
            ImGui::Spacing();

            // CARD DO FORMULÁRIO COM DESIGN FLUIDO E MODERNO
            if (ImGui::BeginChild("CardNovoAgendamento", ImVec2(0, 320), true, ImGuiChildFlags_AlwaysUseWindowPadding))
            {
                // Subtítulo do Card Centralizado
                const char *subTitulo = "Novo Agendamento / Cadastro Rápido";
                float largSub = ImGui::CalcTextSize(subTitulo).x;
                ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - largSub) * 0.5f);
                ImGui::TextColored(ImGui::GetStyle().Colors[ImGuiCol_HeaderActive], "%s", subTitulo);
                ImGui::Spacing();

                // Botões rápidos acumulativos sincronizados com o catálogo
                RenderizarBotoesRapidosServico(db, ctx.usuarioLogadoId, ctx.obsServico, sizeof(ctx.obsServico), &ctx.valorServico);
                ImGui::Spacing();

                if (ImGui::BeginTable("TabelaFormularioCadastro", 2, ImGuiTableFlags_SizingFixedFit, ImVec2(0, 0)))
                {
                    ImGui::TableSetupColumn("Rotulo", ImGuiTableColumnFlags_WidthFixed, 150.0f);
                    ImGui::TableSetupColumn("Campo", ImGuiTableColumnFlags_WidthStretch);

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("Nome do Cliente:");
                    ImGui::TableSetColumnIndex(1);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    ImGui::InputText("##inputCli", ctx.nomeCliente, IM_ARRAYSIZE(ctx.nomeCliente));

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("Telefone:");
                    ImGui::TableSetColumnIndex(1);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    ImGui::InputText("##inputTel", ctx.telefoneCliente, IM_ARRAYSIZE(ctx.telefoneCliente));

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("Observações / Serviço:");
                    ImGui::TableSetColumnIndex(1);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    ImGui::InputTextWithHint("##inputObs", "Clique nos botões acima ou digite...", ctx.obsServico, IM_ARRAYSIZE(ctx.obsServico));

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("Valor (R$):");
                    ImGui::TableSetColumnIndex(1);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    ImGui::InputFloat("##inputVal", &ctx.valorServico, 5.0f, 10.0f, "%.2f");

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("Data e Horário:");
                    ImGui::TableSetColumnIndex(1);

                    // Seleção harmoniosa de Data e Hora
                    ImGui::SetNextItemWidth(270.0f);
                    int indiceAntigo = ctx.dataComboIndex;
                    if (ImGui::Combo("##dataCombo", &ctx.dataComboIndex, diasArr, 7))
                    {
                        std::string dataSelecionada = datasPuras[ctx.dataComboIndex];
                        if (dataSelecionada < dataHojeStr)
                        {
                            ctx.dataComboIndex = indiceAntigo;
                            ctx.mensagemErroConflito = "Aviso: Não é permitido selecionar dias passados!";
                        }
                        else
                        {
                            ctx.mensagemErroConflito = "";
                        }
                    }

                    ImGui::SameLine();
                    const char *horasArr[] = {"08", "09", "10", "11", "12", "13", "14", "15", "16", "17", "18", "19", "20"};
                    ImGui::SetNextItemWidth(60.0f);
                    ImGui::Combo("##horaCombo", &ctx.horaIndex, horasArr, IM_ARRAYSIZE(horasArr));

                    ImGui::SameLine();
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text(":");
                    ImGui::SameLine();

                    const char *minsArr[] = {"00", "30"};
                    ImGui::SetNextItemWidth(60.0f);
                    ImGui::Combo("##minCombo", &ctx.minIndex, minsArr, IM_ARRAYSIZE(minsArr));

                    ImGui::EndTable();
                }

                ImGui::Spacing();
                float larguraDisponivelCard = ImGui::GetContentRegionAvail().x;

                if (BotaoSucesso("Confirmar Agendamento##btnSalvarAgend", ImVec2(larguraDisponivelCard, 34)))
                {
                    if (strlen(ctx.nomeCliente) > 0)
                    {
                        std::string dataSelecionada = datasPuras[ctx.dataComboIndex];
                        if (dataSelecionada < dataHojeStr)
                        {
                            ctx.mensagemErroConflito = "Erro: Não é permitido agendar em datas anteriores!";
                        }
                        else
                        {
                            const char *horasArr[] = {"08", "09", "10", "11", "12", "13", "14", "15", "16", "17", "18", "19", "20"};
                            const char *minsArr[] = {"00", "30"};
                            std::string horaSelecionada = std::string(horasArr[ctx.horaIndex]) + ":" + std::string(minsArr[ctx.minIndex]);
                            std::string dataHoraCompleta = dataSelecionada + " " + horaSelecionada + ":00";

                            // Checagem de conflito isolada por usuario_id e barbeiro_id
                            const char *sqlCheck = "SELECT COUNT(*) FROM agendamentos WHERE usuario_id = ? AND barbeiro_id = ? AND data_hora = ?;";
                            sqlite3_stmt *stmtCheck = nullptr;
                            bool temConflito = false;

                            if (sqlite3_prepare_v2(db, sqlCheck, -1, &stmtCheck, nullptr) == SQLITE_OK)
                            {
                                sqlite3_bind_int(stmtCheck, 1, ctx.usuarioLogadoId);
                                sqlite3_bind_int(stmtCheck, 2, ctx.cadeiraSelecionadaID);
                                sqlite3_bind_text(stmtCheck, 3, dataHoraCompleta.c_str(), -1, SQLITE_TRANSIENT);

                                if (sqlite3_step(stmtCheck) == SQLITE_ROW)
                                {
                                    if (sqlite3_column_int(stmtCheck, 0) > 0)
                                        temConflito = true;
                                }
                                sqlite3_finalize(stmtCheck);
                            }

                            if (temConflito)
                            {
                                ctx.mensagemErroConflito = "Erro: Este horário já está ocupado para este barbeiro!";
                            }
                            else
                            {
                                const char *sqlInsert = "INSERT INTO agendamentos (usuario_id, barbeiro_id, cliente_nome, servico, valor, data_hora) VALUES (?, ?, ?, ?, ?, ?);";
                                sqlite3_stmt *stmt;
                                if (sqlite3_prepare_v2(db, sqlInsert, -1, &stmt, nullptr) == SQLITE_OK)
                                {
                                    sqlite3_bind_int(stmt, 1, ctx.usuarioLogadoId);
                                    sqlite3_bind_int(stmt, 2, ctx.cadeiraSelecionadaID);
                                    sqlite3_bind_text(stmt, 3, ctx.nomeCliente, -1, SQLITE_TRANSIENT);
                                    std::string servicoCompleto = std::string(ctx.obsServico) + " - Tel: " + std::string(ctx.telefoneCliente);
                                    sqlite3_bind_text(stmt, 4, servicoCompleto.c_str(), -1, SQLITE_TRANSIENT);
                                    sqlite3_bind_double(stmt, 5, ctx.valorServico);
                                    sqlite3_bind_text(stmt, 6, dataHoraCompleta.c_str(), -1, SQLITE_TRANSIENT);

                                    sqlite3_step(stmt);
                                    sqlite3_finalize(stmt);

                                    memset(ctx.nomeCliente, 0, sizeof(ctx.nomeCliente));
                                    memset(ctx.telefoneCliente, 0, sizeof(ctx.telefoneCliente));
                                    memset(ctx.obsServico, 0, sizeof(ctx.obsServico));
                                    ctx.valorServico = 0.0f;
                                    ctx.mensagemErroConflito = "";
                                }
                            }
                        }
                    }
                    else
                    {
                        ctx.mensagemErroConflito = "Erro: O nome do cliente é obrigatório!";
                    }
                }
            }
            ImGui::EndChild();

            if (!ctx.mensagemErroConflito.empty())
            {
                ImGui::Spacing();
                float largErr = ImGui::CalcTextSize(ctx.mensagemErroConflito.c_str()).x;
                ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - largErr) * 0.5f);
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 100, 100, 255));
                ImGui::TextWrapped("⚠ %s", ctx.mensagemErroConflito.c_str());
                ImGui::PopStyleColor();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // --- FILTROS CENTRALIZADOS ---
            float larguraJanela = ImGui::GetContentRegionAvail().x;
            ImGui::SetCursorPosX((larguraJanela - 440.0f) * 0.5f);
            ImGui::BeginGroup();
            ImGui::Text("Filtrar:");
            ImGui::SameLine();
            ImGui::RadioButton("Apenas Hoje##f0", &ctx.filtroAgenda, 0);
            ImGui::SameLine();
            ImGui::RadioButton("Próximos 7 Dias##f1", &ctx.filtroAgenda, 1);
            ImGui::SameLine();
            ImGui::RadioButton("Mostrar Todos##f2", &ctx.filtroAgenda, 2);
            ImGui::EndGroup();

            ImGui::Spacing();

            // --- LEGENDA DE CORES CENTRALIZADA ---
            ImGui::SetCursorPosX((larguraJanela - 390.0f) * 0.5f);
            ImVec2 tamBloco(14, 14);
            ImGui::ColorButton("##cHoje", ImVec4(0.2f, 0.9f, 0.2f, 1.0f), ImGuiColorEditFlags_NoTooltip, tamBloco);
            ImGui::SameLine();
            ImGui::Text("Hoje");
            ImGui::SameLine(0, 18);
            ImGui::ColorButton("##cProx", ImVec4(0.9f, 0.9f, 0.2f, 1.0f), ImGuiColorEditFlags_NoTooltip, tamBloco);
            ImGui::SameLine();
            ImGui::Text("1-3 dias");
            ImGui::SameLine(0, 18);
            ImGui::ColorButton("##cDist", ImVec4(0.9f, 0.3f, 0.3f, 1.0f), ImGuiColorEditFlags_NoTooltip, tamBloco);
            ImGui::SameLine();
            ImGui::Text("4d+");
            ImGui::SameLine(0, 18);
            ImGui::ColorButton("##cPass", ImVec4(0.6f, 0.6f, 0.6f, 1.0f), ImGuiColorEditFlags_NoTooltip, tamBloco);
            ImGui::SameLine();
            ImGui::Text("Passados");

            ImGui::Spacing();

            float lucroTotalCadeira = 0.0f;

            // --- TABELA DE AGENDAMENTOS ORGANIZADA E CENTRALIZADA ---
            if (ImGui::BeginTable("TabelaAgendamentos", 6, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 200)))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 40);
                ImGui::TableSetupColumn("Cliente", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Telefone / Obs", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Valor", ImGuiTableColumnFlags_WidthFixed, 85);
                ImGui::TableSetupColumn("Data/Hora", ImGuiTableColumnFlags_WidthFixed, 140);
                ImGui::TableSetupColumn("Ações", ImGuiTableColumnFlags_WidthFixed, 140);
                ImGui::TableHeadersRow();

                // Consulta isolada por usuario_id e barbeiro_id
                std::string sqlAgend = "SELECT id, cliente_nome, servico, valor, data_hora FROM agendamentos "
                                       "WHERE usuario_id = " +
                                       std::to_string(ctx.usuarioLogadoId) +
                                       " AND barbeiro_id = " + std::to_string(ctx.cadeiraSelecionadaID);

                if (ctx.filtroAgenda == 0)
                    sqlAgend += " AND data_hora LIKE '" + dataHojeStr + "%';";
                else if (ctx.filtroAgenda == 1)
                    sqlAgend += " AND data_hora >= '" + std::string(datasPuras[0]) + "' AND data_hora <= '" + std::string(datasPuras[6]) + " 23:59:59';";
                else
                    sqlAgend += ";";

                int idParaConcluir = -1;
                int idParaExcluir = -1;
                std::string clienteConcluir = "";
                std::string servicoConcluir = "";
                double valorConcluir = 0.0;
                std::string dataHoraConcluir = "";

                sqlite3_stmt *stmtAgend = nullptr;
                if (sqlite3_prepare_v2(db, sqlAgend.c_str(), -1, &stmtAgend, nullptr) == SQLITE_OK)
                {
                    while (sqlite3_step(stmtAgend) == SQLITE_ROW)
                    {
                        int idAg = sqlite3_column_int(stmtAgend, 0);
                        const unsigned char *cli = sqlite3_column_text(stmtAgend, 1);
                        const unsigned char *srv = sqlite3_column_text(stmtAgend, 2);
                        double val = sqlite3_column_double(stmtAgend, 3);
                        const unsigned char *dh = sqlite3_column_text(stmtAgend, 4);

                        lucroTotalCadeira += (float)val;

                        std::string nomeCliRow = cli ? std::string((const char *)cli) : "";
                        std::string servSrvRow = srv ? std::string((const char *)srv) : "";
                        std::string dataStr = dh ? std::string((const char *)dh).substr(0, 10) : "";

                        ImVec4 corTexto = ImVec4(0.8f, 0.8f, 0.8f, 1.0f);
                        if (dataStr < dataHojeStr)
                            corTexto = ImVec4(0.6f, 0.6f, 0.6f, 1.0f);
                        else if (dataStr == dataHojeStr)
                            corTexto = ImVec4(0.2f, 0.9f, 0.2f, 1.0f);
                        else
                        {
                            int anoH, mesH, diaH, anoD, mesD, diaD;
                            sscanf(dataHojeStr.c_str(), "%d-%d-%d", &anoH, &mesH, &diaH);
                            sscanf(dataStr.c_str(), "%d-%d-%d", &anoD, &mesD, &diaD);
                            long diasDif = (anoD * 365 + mesD * 31 + diaD) - (anoH * 365 + mesH * 31 + diaH);

                            if (diasDif >= 1 && diasDif <= 3)
                                corTexto = ImVec4(0.9f, 0.9f, 0.2f, 1.0f);
                            else if (diasDif > 3)
                                corTexto = ImVec4(0.9f, 0.3f, 0.3f, 1.0f);
                        }

                        ImGui::TableNextRow();
                        ImGui::PushID(idAg);

                        // ID Centralizado
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("%d", idAg);

                        // Nome e Serviços
                        ImGui::TableSetColumnIndex(1);
                        ImGui::Text("%s", nomeCliRow.c_str());

                        ImGui::TableSetColumnIndex(2);
                        ImGui::Text("%s", servSrvRow.c_str());

                        // Valor R$
                        ImGui::TableSetColumnIndex(3);
                        ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "R$ %.2f", val);

                        // Data/Hora
                        ImGui::TableSetColumnIndex(4);
                        ImGui::TextColored(corTexto, "%s", dh ? (const char *)dh : "");

                        // Ações compactas e alinhadas
                        ImGui::TableSetColumnIndex(5);
                        if (BotaoSucesso("Feito##btnFeito", ImVec2(60, 24)))
                        {
                            idParaConcluir = idAg;
                            clienteConcluir = nomeCliRow;
                            servicoConcluir = servSrvRow;
                            valorConcluir = val;
                            dataHoraConcluir = dh ? (const char *)dh : dataHojeStr;
                        }

                        ImGui::SameLine();

                        if (BotaoCancelar("Excluir##btnDel", ImVec2(65, 24)))
                        {
                            idParaExcluir = idAg;
                        }

                        ImGui::PopID();
                    }

                    sqlite3_finalize(stmtAgend);
                }

                ImGui::EndTable();

                // Processamento de Banco de Dados sem Crash (isolado por usuario_id)
                if (idParaConcluir != -1)
                {
                    const char *sqlInsereHist = "INSERT INTO faturamento_historico (usuario_id, barbeiro_id, cliente, servico, valor, data) VALUES (?, ?, ?, ?, ?, ?);";
                    sqlite3_stmt *stmtHistIns;
                    if (sqlite3_prepare_v2(db, sqlInsereHist, -1, &stmtHistIns, nullptr) == SQLITE_OK)
                    {
                        sqlite3_bind_int(stmtHistIns, 1, ctx.usuarioLogadoId);
                        sqlite3_bind_int(stmtHistIns, 2, ctx.cadeiraSelecionadaID);
                        sqlite3_bind_text(stmtHistIns, 3, clienteConcluir.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_text(stmtHistIns, 4, servicoConcluir.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_double(stmtHistIns, 5, valorConcluir);
                        sqlite3_bind_text(stmtHistIns, 6, dataHoraConcluir.c_str(), -1, SQLITE_TRANSIENT);

                        sqlite3_step(stmtHistIns);
                        sqlite3_finalize(stmtHistIns);
                    }

                    std::string sqlDel = "DELETE FROM agendamentos WHERE id = " + std::to_string(idParaConcluir) +
                                         " AND usuario_id = " + std::to_string(ctx.usuarioLogadoId) + ";";
                    sqlite3_exec(db, sqlDel.c_str(), 0, 0, 0);

                    CarregarHistoricoCadeira(db, ctx.usuarioLogadoId, ctx.cadeiraSelecionadaID, 30);
                }
                if (idParaExcluir != -1)
                {
                    std::string sqlDelAgend = "DELETE FROM agendamentos WHERE id = " + std::to_string(idParaExcluir) +
                                              " AND usuario_id = " + std::to_string(ctx.usuarioLogadoId) + ";";
                    sqlite3_exec(db, sqlDelAgend.c_str(), 0, 0, 0);
                }

                ImGui::Spacing();

                // Totalizador Centralizado no Rodapé
                float largLucro = 320.0f;
                ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - largLucro) * 0.5f);
                ImGui::Text("Lucro Total da Cadeira no Filtro:");
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.4f, 1.0f), "R$ %.2f", lucroTotalCadeira);
            }
        }

        ImGui::EndPopup();
    }
}

void RenderizarModalAdicionarFoto(sqlite3 *db)
{
    if (!ctx.modalAdicionarFoto)
        return;

    ImGui::OpenPopup("Alterar Foto do Barbeiro##modalFoto");

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Alterar Foto do Barbeiro##modalFoto", &ctx.modalAdicionarFoto, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text("Informe o caminho ou selecione a imagem do barbeiro:");
        ImGui::Spacing();

        ImGui::PushItemWidth(260.0f);
        ImGui::InputText("##caminhoFotoInput", ctx.caminhoFotoInput, sizeof(ctx.caminhoFotoInput));
        ImGui::PopItemWidth();

        ImGui::SameLine();

        // Botão para abrir o seletor de arquivos do Windows
        if (ImGui::Button("Procurar...##btnArquivo"))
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
            ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

            if (GetOpenFileNameA(&ofn) == TRUE)
            {
                snprintf(ctx.caminhoFotoInput, sizeof(ctx.caminhoFotoInput), "%s", ofn.lpstrFile);
            }
        }

        ImGui::TextDisabled("Exemplo: C:\\fotos\\barbeiro.png");
        ImGui::Separator();
        ImGui::Spacing();

        // Botão Salvar
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.6f, 0.3f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.3f, 0.7f, 0.4f, 1.0f));
        if (ImGui::Button("Salvar Foto", ImVec2(120, 30)))
        {
            std::string sqlUpdate = "UPDATE barbeiros SET foto_path = ? WHERE id = ?;";
            sqlite3_stmt *stmt = nullptr;

            if (sqlite3_prepare_v2(db, sqlUpdate.c_str(), -1, &stmt, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_text(stmt, 1, ctx.caminhoFotoInput, -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(stmt, 2, ctx.cadeiraSelecionadaID);

                if (sqlite3_step(stmt) == SQLITE_DONE)
                {
                    // Limpa do cache para forçar a nova leitura/renderização imediata na tela
                    g_cacheTexturasBarbeiros.erase(ctx.caminhoFotoInput);
                }
                sqlite3_finalize(stmt);
            }

            ctx.modalAdicionarFoto = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();

        // Botão Cancelar
        if (ImGui::Button("Cancelar", ImVec2(100, 30)))
        {
            ctx.modalAdicionarFoto = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void FecharModaisBarbearia()
{
    ctx.modalReceberPix = false;
    ctx.modalConfigPix = false;
    ctx.modalAdicionar = false;
    ctx.modalEditar = false;
    ctx.modalEncaixe = false;
    ctx.modalExcluir = false;
    ctx.modalGerenciar = false;

    // 3. Reseta seleções e histórico interno
    ctx.cadeiraSelecionadaID = 0;
    ctx.cadeiraSelecionadaParaEncaixe = 0;
    ctx.mostrandoHistorico = false;
}

void ResetarSessaoBarbearia()
{
    ctx.usuarioLogadoId = 0;
    ctx.cadeiraSelecionadaID = -1;
    ctx.cadeiraSelecionadaParaEncaixe = -1;
    g_ComandasPorCadeira.clear();
    listaHistoricoCadeira.clear();
    memset(ctx.chavePixMain, 0, sizeof(ctx.chavePixMain));
    memset(ctx.nomeTitularPix, 0, sizeof(ctx.nomeTitularPix));
    memset(ctx.caminhoQrCode, 0, sizeof(ctx.caminhoQrCode));
}