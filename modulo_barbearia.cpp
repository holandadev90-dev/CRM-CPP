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

    // --- 1. CONFIGURAÇÃO RESPONSIVA (MOBILE & DESKTOP) ---
    ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    bool isMobile = (displaySize.x < 600.0f);

    float modalW = isMobile ? (displaySize.x * 0.96f) : 560.0f;
    float modalH = isMobile ? (displaySize.y * 0.92f) : (std::min)(720.0f, displaySize.y * 0.90f);

    ImGui::SetNextWindowSize(ImVec2(modalW, modalH), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    // Fundo escuro (Overlay)
    ImDrawList *draw_list = ImGui::GetBackgroundDrawList();
    draw_list->AddRectFilled(ImVec2(0, 0), displaySize, IM_COL32(0, 0, 0, 175));

    static float valorServico = 0.0f;
    static int ultimoBarbeiroCarregado = -1;
    static int selectedProdIdx = 0;
    static int qtdAdicionar = 1;
    static bool mostrarAvisoEstoqueComanda = false;
    static std::string msgErroEstoqueComanda = "";
    static int formaPagamento = 0; // 0: Pix, 1: Cartão, 2: Dinheiro
    static float valorPagoDinheiro = 0.0f;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(isMobile ? 12.0f : 18.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);

    if (ImGui::Begin("Fechamento de Comanda##ModalFechamento", &ctx.modalFechamento, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize))
    {
        ImGui::SetWindowFocus();
        float availW = ImGui::GetContentRegionAvail().x;
        float btnHeight = isMobile ? 38.0f : 32.0f; // Botões mais altos no celular para facilitar o toque

        // Cabeçalho Limpo
        ImGui::TextColored(ImVec4(0.25f, 0.85f, 0.45f, 1.0f), "🧾 COMANDA - ESTAÇÃO / CADEIRA #%d", ctx.cadeiraSelecionadaID);
        ImGui::Separator();
        ImGui::Spacing();

        sqlite3 *dbAtivo = (db != nullptr) ? db : ::db;

        // Carrega valor inicial do agendamento
        if (ultimoBarbeiroCarregado != ctx.cadeiraSelecionadaID)
        {
            bool encontrouValor = false;
            std::string sqlValor = "SELECT valor FROM agendamentos WHERE barbeiro_id = ? ORDER BY data_hora ASC LIMIT 1;";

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
                valorServico = 20.0f;

            ultimoBarbeiroCarregado = ctx.cadeiraSelecionadaID;
            valorPagoDinheiro = 0.0f;
        }

        // =========================================================================
        // CARD 1: VALOR DO SERVIÇO PRINCIPAL
        // =========================================================================
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.15f, 0.18f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::BeginChild("CardServico", ImVec2(availW, isMobile ? 76.0f : 68.0f), true, ImGuiWindowFlags_NoScrollbar);
        {
            ImGui::TextColored(ImVec4(0.7f, 0.8f, 0.9f, 1.0f), "✂️ Valor do Serviço Principal (R$):");
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputFloat("##valServico", &valorServico, 5.0f, 10.0f, "R$ %.2f");
            if (valorServico < 0.0f)
                valorServico = 0.0f;
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImGui::Spacing();

        // =========================================================================
        // CARD 2: ADICIONAR CONSUMO / PRODUTOS EXTRAS
        // =========================================================================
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
                        listaProdutos.push_back(item);
                }
                sqlite3_finalize(stmtEst);
            }
        }

        if (selectedProdIdx >= (int)listaProdutos.size())
            selectedProdIdx = 0;

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.15f, 0.18f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        float cardConsumoH = isMobile ? 225.0f : 195.0f;
        ImGui::BeginChild("CardConsumo", ImVec2(availW, cardConsumoH), true, ImGuiWindowFlags_NoScrollbar);
        {
            ImGui::TextColored(ImVec4(0.35f, 0.75f, 0.95f, 1.0f), "📦 Adicionar Produtos / Serviços Extras:");

            if (ImGui::BeginListBox("##ListaProdutosComanda", ImVec2(-FLT_MIN, 105.0f)))
            {
                for (int i = 0; i < (int)listaProdutos.size(); i++)
                {
                    const bool is_selected = (selectedProdIdx == i);
                    char itemBuf[180];

                    if (listaProdutos[i].tipo != "Servico" && listaProdutos[i].qtdEstoque <= 0)
                        snprintf(itemBuf, sizeof(itemBuf), "%s  |  R$ %.2f  [ESGOTADO]", listaProdutos[i].nome.c_str(), listaProdutos[i].preco);
                    else if (listaProdutos[i].tipo == "Servico")
                        snprintf(itemBuf, sizeof(itemBuf), "%s  |  R$ %.2f  (Serviço)", listaProdutos[i].nome.c_str(), listaProdutos[i].preco);
                    else
                        snprintf(itemBuf, sizeof(itemBuf), "%s  |  R$ %.2f  (Est: %d)", listaProdutos[i].nome.c_str(), listaProdutos[i].preco, listaProdutos[i].qtdEstoque);

                    if (ImGui::Selectable(itemBuf, is_selected))
                        selectedProdIdx = i;

                    if (is_selected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndListBox();
            }

            ImGui::Spacing();

            bool itemSemEstoque = false;
            if (!listaProdutos.empty() && selectedProdIdx < (int)listaProdutos.size())
            {
                if (listaProdutos[selectedProdIdx].tipo != "Servico" && listaProdutos[selectedProdIdx].qtdEstoque <= 0)
                    itemSemEstoque = true;
            }

            // Linha de Quantidade + Botão Lançar (Adaptável Mobile/PC)
            ImGui::AlignTextToFramePadding();
            ImGui::Text("Qtd:");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(isMobile ? (ImGui::GetContentRegionAvail().x) : 110.0f);
            ImGui::InputInt("##qtdProdInput", &qtdAdicionar);
            if (qtdAdicionar < 1)
                qtdAdicionar = 1;

            if (!isMobile)
                ImGui::SameLine();
            else
                ImGui::Spacing();

            if (itemSemEstoque)
                ImGui::BeginDisabled();

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.45f, 0.70f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.55f, 0.85f, 1.0f));
            float btnLancarW = isMobile ? -FLT_MIN : ImGui::GetContentRegionAvail().x;
            if (ImGui::Button("+ Lançar na Comanda", ImVec2(btnLancarW, btnHeight)))
            {
                if (!listaProdutos.empty() && selectedProdIdx < (int)listaProdutos.size())
                {
                    ItemEstoqueLocal prodSel = listaProdutos[selectedProdIdx];
                    int qtdJaNaComanda = 0;
                    for (const auto &item : comandaDaCadeira)
                    {
                        if (item.produto_id == prodSel.id)
                            qtdJaNaComanda += item.quantidade;
                    }

                    if (prodSel.tipo != "Servico" && (qtdJaNaComanda + qtdAdicionar) > prodSel.qtdEstoque)
                    {
                        msgErroEstoqueComanda = "Estoque insuficiente para '" + prodSel.nome + "'.\n" +
                                                "Disponível: " + std::to_string(prodSel.qtdEstoque) + " un.\n" +
                                                "Já na comanda: " + std::to_string(qtdJaNaComanda) + " un.";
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
            ImGui::PopStyleColor(2);

            if (itemSemEstoque)
                ImGui::EndDisabled();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImGui::Spacing();

        // =========================================================================
        // CARD 3: ITENS LANÇADOS NA COMANDA (TABELA COM SCROLL HORIZONTAL)
        // =========================================================================
        ImGui::TextDisabled("📋 Itens Consumidos (%d):", (int)comandaDaCadeira.size());
        float totalProdutosConsumidos = 0.0f;

        ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY;
        if (ImGui::BeginTable("TabelaComandaItens", 5, tableFlags, ImVec2(availW, 115.0f)))
        {
            ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthFixed, isMobile ? 130.0f : 190.0f);
            ImGui::TableSetupColumn("Qtd", ImGuiTableColumnFlags_WidthFixed, 38.0f);
            ImGui::TableSetupColumn("Unit.", ImGuiTableColumnFlags_WidthFixed, 68.0f);
            ImGui::TableSetupColumn("Subtotal", ImGuiTableColumnFlags_WidthFixed, 75.0f);
            ImGui::TableSetupColumn("Rem.", ImGuiTableColumnFlags_WidthFixed, 42.0f);
            ImGui::TableHeadersRow();

            for (size_t i = 0; i < comandaDaCadeira.size(); i++)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%s", comandaDaCadeira[i].nome.c_str());

                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%dx", comandaDaCadeira[i].quantidade);

                ImGui::TableSetColumnIndex(2);
                ImGui::Text("R$%.2f", comandaDaCadeira[i].preco_unitario);

                ImGui::TableSetColumnIndex(3);
                ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.5f, 1.0f), "R$%.2f", comandaDaCadeira[i].subtotal);

                ImGui::TableSetColumnIndex(4);
                ImGui::PushID(static_cast<int>(i));
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.2f, 0.2f, 1.0f));
                if (ImGui::Button("X", ImVec2(34, 22)))
                {
                    comandaDaCadeira.erase(comandaDaCadeira.begin() + i);
                    ImGui::PopStyleColor();
                    ImGui::PopID();
                    break;
                }
                ImGui::PopStyleColor();
                ImGui::PopID();

                totalProdutosConsumidos += comandaDaCadeira[i].subtotal;
            }
            ImGui::EndTable();
        }

        ImGui::Spacing();

        // =========================================================================
        // CARD 4: PAGAMENTO E TOTAL EM DESTAQUE
        // =========================================================================
        float valorTotalFinal = valorServico + totalProdutosConsumidos;

        // Barra de Total Geral
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.22f, 0.14f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::BeginChild("CardTotal", ImVec2(availW, 42.0f), true, ImGuiWindowFlags_NoScrollbar);
        {
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f);
            ImGui::Text("TOTAL A PAGAR:");
            ImGui::SameLine();
            char totalTxt[64];
            snprintf(totalTxt, sizeof(totalTxt), "R$ %.2f", valorTotalFinal);
            float txtW = ImGui::CalcTextSize(totalTxt).x;
            ImGui::SetCursorPosX(availW - txtW - 14.0f);
            ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.45f, 1.0f), "%s", totalTxt);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImGui::Spacing();
        ImGui::Text("💳 Forma de Pagamento:");

        // Botões estilo "Pill / Card" fáceis de clicar com o dedo (dividem a largura em 3)
        float payBtnW = (availW - (ImGui::GetStyle().ItemSpacing.x * 2.0f)) / 3.0f;
        const char *nomesPag[3] = {"📱 Pix", "💳 Cartão", "💵 Dinheiro"};
        for (int p = 0; p < 3; p++)
        {
            if (p > 0)
                ImGui::SameLine();
            bool selecionado = (formaPagamento == p);
            if (selecionado)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.55f, 0.85f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.25f, 0.60f, 0.90f, 1.0f));
            }
            else
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.20f, 0.24f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.27f, 0.32f, 1.0f));
            }

            if (ImGui::Button(nomesPag[p], ImVec2(payBtnW, btnHeight)))
            {
                formaPagamento = p;
                if (p == 2 && valorPagoDinheiro < valorTotalFinal)
                    valorPagoDinheiro = valorTotalFinal;
            }
            ImGui::PopStyleColor(2);
        }

        ImGui::Spacing();

        // Painel Dinâmico conforme Forma de Pagamento
        if (formaPagamento == 2)
        {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.14f, 0.14f, 0.17f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
            ImGui::BeginChild("PainelDinheiro", ImVec2(availW, isMobile ? 88.0f : 78.0f), true, ImGuiWindowFlags_NoScrollbar);

            ImGui::Text("Valor Recebido (R$):");
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (valorPagoDinheiro == 0.0f && valorTotalFinal > 0.0f)
                valorPagoDinheiro = valorTotalFinal;

            ImGui::InputFloat("##valorPagoInput", &valorPagoDinheiro, 5.0f, 10.0f, "R$ %.2f");

            float troco = valorPagoDinheiro - valorTotalFinal;
            if (troco >= 0.0f)
                ImGui::TextColored(ImVec4(0.25f, 0.95f, 0.4f, 1.0f), "💵 TROCO A DEVOLVER: R$ %.2f", troco);
            else
                ImGui::TextColored(ImVec4(0.95f, 0.3f, 0.3f, 1.0f), "⚠️ Faltam R$ %.2f", -troco);

            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }
        else if (formaPagamento == 1)
        {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.11f, 0.16f, 0.22f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
            ImGui::BeginChild("PainelCartao", ImVec2(availW, 56.0f), true, ImGuiWindowFlags_NoScrollbar);
            ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "💳 Passe R$ %.2f na maquininha", valorTotalFinal);
            ImGui::TextDisabled("Clique em Confirmar após aprovação.");
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }
        else if (formaPagamento == 0)
        {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.16f, 0.12f, 0.22f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
            ImGui::BeginChild("PainelPix", ImVec2(availW, 56.0f), true, ImGuiWindowFlags_NoScrollbar);
            ImGui::TextColored(ImVec4(0.85f, 0.5f, 1.0f, 1.0f), "📱 Cobrança Pix: R$ %.2f", valorTotalFinal);
            ImGui::TextDisabled("O QR Code será exibido ao confirmar.");
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // =========================================================================
        // RODAPÉ: AÇÕES DE FINALIZAÇÃO (65% CONFIRMAR / 35% CANCELAR)
        // =========================================================================
        bool pagamentoValido = (formaPagamento != 2) || (valorPagoDinheiro >= valorTotalFinal);
        float spacing = ImGui::GetStyle().ItemSpacing.x;
        float wConfirmar = (availW - spacing) * 0.65f;
        float wCancelar = (availW - spacing) * 0.35f;
        float footerBtnH = isMobile ? 42.0f : 38.0f;

        if (!pagamentoValido)
            ImGui::BeginDisabled();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.62f, 0.28f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.72f, 0.34f, 1.0f));
        if (ImGui::Button("✅ Confirmar", ImVec2(wConfirmar, footerBtnH)))
        {
            if (dbAtivo && ctx.usuarioLogadoId > 0)
            {
                int donoEstabId = ctx.usuarioLogadoId;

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
                ctx.modalReceberPix = true;

            comandaDaCadeira.clear();
            ctx.modalFechamento = false;
            ultimoBarbeiroCarregado = -1;
            valorPagoDinheiro = 0.0f;
        }
        ImGui::PopStyleColor(2);

        if (!pagamentoValido)
            ImGui::EndDisabled();

        ImGui::SameLine();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.28f, 0.28f, 0.32f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.38f, 0.38f, 0.42f, 1.0f));
        if (ImGui::Button("Cancelar", ImVec2(wCancelar, footerBtnH)))
        {
            ctx.modalFechamento = false;
            ultimoBarbeiroCarregado = -1;
        }
        ImGui::PopStyleColor(2);

        // Popup de Aviso de Estoque (Também responsivo)
        if (mostrarAvisoEstoqueComanda)
        {
            ImGui::OpenPopup("Aviso de Estoque##ModalComandaEstoque");
            mostrarAvisoEstoqueComanda = false;
        }

        ImGui::SetNextWindowSize(ImVec2(isMobile ? (displaySize.x * 0.88f) : 380.0f, 0.0f), ImGuiCond_Always);
        if (ImGui::BeginPopupModal("Aviso de Estoque##ModalComandaEstoque", NULL, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "⚠️ Estoque Insuficiente!");
            ImGui::Spacing();
            ImGui::TextWrapped("%s", msgErroEstoqueComanda.c_str());
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            if (ImGui::Button("Entendido", ImVec2(-FLT_MIN, 38)))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        ImGui::End();
    }
    ImGui::PopStyleVar(2);
}

// ========================== FUNÇÕES DE RENDERIZAÇÃO DE MODAIS ======================
// ===================================================================================

void RenderizarModalAdicionarCadeira(sqlite3 *db)
{
    if (ctx.modalAdicionar)
    {
        ImGui::OpenPopup("Nova Estação / Barbeiro###ModalAdicionarBarbeiroUnico");
        ctx.modalAdicionar = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    float telaW = ImGui::GetIO().DisplaySize.x;
    float modalW = (telaW < 420.0f) ? (telaW - 24.0f) : 380.0f;

    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(modalW, 0.0f), ImGuiCond_Always);

    if (ImGui::BeginPopupModal("Nova Estação / Barbeiro###ModalAdicionarBarbeiroUnico", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        ImGui::TextWrapped("Cadastrar Novo Barbeiro / Cadeira");
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextDisabled("Nome do Barbeiro ou Estação:");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##inputNovoBarb", "Ex: Cadeira 01 - João", ctx.novoNomeBarbeiro, IM_ARRAYSIZE(ctx.novoNomeBarbeiro));
        ImGui::Spacing();
        ImGui::Spacing();

        float btnW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.6f, 0.3f, 1.0f));
        if (ImGui::Button("Salvar Cadeira##btnSalvarBarb", ImVec2(btnW, 36.0f)))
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
        if (ImGui::Button("Cancelar##btnCancelBarb", ImVec2(btnW, 36.0f)))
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
        ImGui::OpenPopup("Editar Barbeiro / Cadeira###ModalEditarBarbeiroUnico");
        ctx.modalEditar = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    float telaW = ImGui::GetIO().DisplaySize.x;
    float modalW = (telaW < 420.0f) ? (telaW - 24.0f) : 380.0f;

    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(modalW, 0.0f), ImGuiCond_Always);

    if (ImGui::BeginPopupModal("Editar Barbeiro / Cadeira###ModalEditarBarbeiroUnico", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        ImGui::TextWrapped("Editar Nome do Barbeiro (ID: %d)", ctx.cadeiraSelecionadaID);
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextDisabled("Novo Nome:");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##inputEditBarb", "Digite o novo nome...", ctx.editNomeBarbeiro, IM_ARRAYSIZE(ctx.editNomeBarbeiro));
        ImGui::Spacing();
        ImGui::Spacing();

        float btnW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.6f, 0.3f, 1.0f));
        if (ImGui::Button("Atualizar Nome##btnUpdateBarb", ImVec2(btnW, 36.0f)))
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
        ImGui::PopStyleColor();

        ImGui::SameLine();
        if (ImGui::Button("Cancelar##btnCancelEdit", ImVec2(btnW, 36.0f)))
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

    // --- 1. DETECÇÃO DE TELA (MOBILE VS DESKTOP) ---
    ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    bool isMobile = (displaySize.x < 600.0f);

    float modalW = isMobile ? (displaySize.x * 0.94f) : 500.0f;
    float modalH = isMobile ? (displaySize.y * 0.86f) : (std::min)(540.0f, displaySize.y * 0.85f);

    ImGui::SetNextWindowSize(ImVec2(modalW, modalH), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(isMobile ? 12.0f : 16.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);

    if (ImGui::BeginPopupModal("Configurar Botões de Serviço###ModalCatalogoServicos", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        static char novoNome[100] = "";
        static float novoValor = 0.0f;
        static int idEditando = -1;
        static int idConfirmarExclusao = -1;

        float availW = ImGui::GetContentRegionAvail().x;
        float btnH = isMobile ? 38.0f : 32.0f;
        float spacing = ImGui::GetStyle().ItemSpacing.x;

        ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "⚙️ Serviços Rápidos do Estabelecimento");
        ImGui::TextWrapped("Estes botões aparecem no atendimento e agendamento.");
        ImGui::Spacing();

        // =====================================================================
        // 1. CARD DE CADASTRO / EDIÇÃO DO SERVIÇO
        // =====================================================================
        ImGui::PushStyleColor(ImGuiCol_ChildBg, idEditando != -1 ? ImVec4(0.14f, 0.20f, 0.28f, 1.0f) : ImVec4(0.13f, 0.15f, 0.18f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);

        float cardFormH = isMobile ? (idEditando != -1 ? 185.0f : 142.0f) : 112.0f;
        if (ImGui::BeginChild("CardFormCatalogo", ImVec2(availW, cardFormH), true, ImGuiWindowFlags_NoScrollbar))
        {
            float innerW = ImGui::GetContentRegionAvail().x;

            if (idEditando != -1)
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.30f, 1.0f), "✏️ Editando Serviço #%d:", idEditando);
            else
                ImGui::TextDisabled("➕ Adicionar Novo Botão:");

            if (isMobile)
            {
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputTextWithHint("##cat_nome", "Nome (Ex: Corte Degradê)", novoNome, sizeof(novoNome));

                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputFloat("##cat_val", &novoValor, 0.0f, 0.0f, "Valor: R$ %.2f");
                if (novoValor < 0.0f)
                    novoValor = 0.0f;

                bool podeSalvar = (strlen(novoNome) > 0 && novoValor >= 0.0f);
                if (!podeSalvar)
                    ImGui::BeginDisabled();

                float wSalvar = (idEditando != -1) ? (innerW - spacing) * 0.62f : -FLT_MIN;
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.60f, 0.30f, 1.0f));
                if (ImGui::Button(idEditando == -1 ? "+ Adicionar Botão" : "✅ Salvar Alteração", ImVec2(wSalvar, btnH)))
                {
                    if (db != nullptr)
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
                    }
                    memset(novoNome, 0, sizeof(novoNome));
                    novoValor = 0.0f;
                }
                ImGui::PopStyleColor();
                if (!podeSalvar)
                    ImGui::EndDisabled();

                if (idEditando != -1)
                {
                    ImGui::SameLine();
                    if (ImGui::Button("Cancelar", ImVec2((innerW - spacing) * 0.38f, btnH)))
                    {
                        idEditando = -1;
                        memset(novoNome, 0, sizeof(novoNome));
                        novoValor = 0.0f;
                    }
                }
            }
            else
            {
                // Layout Desktop em linha proporcional sem estourar a borda
                float wVal = 110.0f;
                float wBtn = (idEditando != -1) ? 140.0f : 105.0f;
                float wNome = innerW - wVal - wBtn - (spacing * 2.0f);

                ImGui::SetNextItemWidth(wNome);
                ImGui::InputTextWithHint("##cat_nome", "Ex: Corte Degradê / Escova", novoNome, sizeof(novoNome));

                ImGui::SameLine();
                ImGui::SetNextItemWidth(wVal);
                ImGui::InputFloat("##cat_val", &novoValor, 0.0f, 0.0f, "R$ %.2f");
                if (novoValor < 0.0f)
                    novoValor = 0.0f;

                ImGui::SameLine();
                bool podeSalvar = (strlen(novoNome) > 0 && novoValor >= 0.0f);
                if (!podeSalvar)
                    ImGui::BeginDisabled();

                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.60f, 0.30f, 1.0f));
                if (ImGui::Button(idEditando == -1 ? "+ Adicionar" : "Salvar", ImVec2(idEditando != -1 ? 82.0f : wBtn, 0.0f)))
                {
                    if (db != nullptr)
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
                    }
                    memset(novoNome, 0, sizeof(novoNome));
                    novoValor = 0.0f;
                }
                ImGui::PopStyleColor();
                if (!podeSalvar)
                    ImGui::EndDisabled();

                if (idEditando != -1)
                {
                    ImGui::SameLine();
                    if (ImGui::Button("X##cancEd", ImVec2(48.0f, 0.0f)))
                    {
                        idEditando = -1;
                        memset(novoNome, 0, sizeof(novoNome));
                        novoValor = 0.0f;
                    }
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImGui::Spacing();
        ImGui::TextDisabled("💡 Dê 2 toques/cliques em um serviço para editar:");
        ImGui::Spacing();

        // =====================================================================
        // 2. LISTA DE SERVIÇOS (CARDS NO CELULAR / TABELA NO DESKTOP)
        // =====================================================================
        auto itens = CarregarCatalogoServicos(db, usuarioId);
        float altLista = ImGui::GetContentRegionAvail().y - (btnH + 14.0f);
        if (altLista < 140.0f)
            altLista = 140.0f;

        auto IniciarEdicaoServico = [&](const auto &it)
        {
            idEditando = it.id;
            idConfirmarExclusao = -1;
            snprintf(novoNome, sizeof(novoNome), "%s", it.nome.c_str());
            novoValor = (float)it.valor;
        };

        auto ExcluirServicoBanco = [&](int idServ)
        {
            if (db != nullptr)
            {
                sqlite3_stmt *stmtDel = nullptr;
                if (sqlite3_prepare_v2(db, "DELETE FROM catalogo_servicos WHERE id = ? AND usuario_id = ?;", -1, &stmtDel, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmtDel, 1, idServ);
                    sqlite3_bind_int(stmtDel, 2, usuarioId);
                    sqlite3_step(stmtDel);
                    sqlite3_finalize(stmtDel);
                }
            }
            if (idEditando == idServ)
            {
                idEditando = -1;
                memset(novoNome, 0, sizeof(novoNome));
                novoValor = 0.0f;
            }
            idConfirmarExclusao = -1;
        };

        if (isMobile)
        {
            if (ImGui::BeginChild("ListaCatalogoMobile", ImVec2(availW, altLista), false))
            {
                float innerW = ImGui::GetContentRegionAvail().x;
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);

                for (const auto &it : itens)
                {
                    ImGui::PushID(it.id);
                    bool emEdicao = (idEditando == it.id);
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, emEdicao ? ImVec4(0.16f, 0.24f, 0.34f, 1.0f) : ImVec4(0.14f, 0.16f, 0.20f, 1.0f));

                    if (ImGui::BeginChild("CardItemCat", ImVec2(innerW, 64.0f), true, ImGuiWindowFlags_NoScrollbar))
                    {
                        float cW = ImGui::GetContentRegionAvail().x;
                        float botoesW = (idConfirmarExclusao == it.id) ? 128.0f : 122.0f;

                        ImGui::BeginGroup();
                        {
                            ImGui::PushTextWrapPos(cW - botoesW - 6.0f);
                            ImGui::TextColored(ImVec4(0.95f, 0.96f, 0.98f, 1.0f), "%s", it.nome.c_str());
                            ImGui::PopTextWrapPos();
                            ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.50f, 1.0f), "R$ %.2f", it.valor);
                        }
                        ImGui::EndGroup();

                        // 2 cliques / 2 toques no card inteiro para editar
                        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
                        {
                            IniciarEdicaoServico(it);
                        }

                        ImGui::SameLine(cW - botoesW);
                        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f);

                        if (idConfirmarExclusao == it.id)
                        {
                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.20f, 0.20f, 1.0f));
                            if (ImGui::Button("Sim?##okDelCat", ImVec2(64.0f, 36.0f)))
                            {
                                ExcluirServicoBanco(it.id);
                            }
                            ImGui::PopStyleColor();
                            ImGui::SameLine(0, 4.0f);
                            if (ImGui::Button("Não##noDelCat", ImVec2(56.0f, 36.0f)))
                            {
                                idConfirmarExclusao = -1;
                            }
                        }
                        else
                        {
                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.52f, 0.45f, 1.0f));
                            if (ImGui::Button("Editar", ImVec2(58.0f, 36.0f)))
                            {
                                IniciarEdicaoServico(it);
                            }
                            ImGui::PopStyleColor();

                            ImGui::SameLine(0, 4.0f);
                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.22f, 0.22f, 0.90f));
                            if (ImGui::Button("Excluir", ImVec2(60.0f, 36.0f)))
                            {
                                idConfirmarExclusao = it.id;
                            }
                            ImGui::PopStyleColor();
                        }
                    }
                    ImGui::EndChild();

                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
                    {
                        IniciarEdicaoServico(it);
                    }

                    ImGui::PopStyleColor();
                    ImGui::PopID();
                    ImGui::Spacing();
                }

                ImGui::PopStyleVar();
            }
            ImGui::EndChild();
        }
        else
        {
            if (ImGui::BeginTable("TabelaCatalogoServicos", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(availW, altLista)))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Serviço / Botão", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Preço Padrão", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                ImGui::TableSetupColumn("Ações", ImGuiTableColumnFlags_WidthFixed, 130.0f);
                ImGui::TableHeadersRow();

                for (const auto &it : itens)
                {
                    ImGui::PushID(it.id);
                    ImGui::TableNextRow();

                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(it.nome.c_str());
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
                        IniciarEdicaoServico(it);

                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextColored(ImVec4(0.3f, 0.95f, 0.5f, 1.0f), "R$ %.2f", it.valor);

                    ImGui::TableSetColumnIndex(2);
                    if (idConfirmarExclusao == it.id)
                    {
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.20f, 0.20f, 1.0f));
                        if (ImGui::SmallButton("Confirmar?"))
                            ExcluirServicoBanco(it.id);
                        ImGui::PopStyleColor();
                        ImGui::SameLine();
                        if (ImGui::SmallButton("X"))
                            idConfirmarExclusao = -1;
                    }
                    else
                    {
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.52f, 0.45f, 1.0f));
                        if (ImGui::SmallButton("Editar"))
                            IniciarEdicaoServico(it);
                        ImGui::PopStyleColor();

                        ImGui::SameLine();
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.22f, 0.22f, 0.90f));
                        if (ImGui::SmallButton("Excluir"))
                            idConfirmarExclusao = it.id;
                        ImGui::PopStyleColor();
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.48f, 0.42f, 1.0f));
        if (ImGui::Button("✅ Concluir", ImVec2(-FLT_MIN, btnH)))
        {
            idEditando = -1;
            idConfirmarExclusao = -1;
            memset(novoNome, 0, sizeof(novoNome));
            novoValor = 0.0f;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();

        ImGui::EndPopup();
    }

    ImGui::PopStyleVar(2);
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
        ImGui::OpenPopup("Confirmar Exclusão###ModalExcluirBarbeiroUnico");
        ctx.modalExcluir = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    float telaW = ImGui::GetIO().DisplaySize.x;
    bool isMobileModal = (telaW < 450.0f);
    float modalW = isMobileModal ? (telaW - 24.0f) : 410.0f;

    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(modalW, 0.0f), ImGuiCond_Always);

    if (ImGui::BeginPopupModal("Confirmar Exclusão###ModalExcluirBarbeiroUnico", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Seguranca: Confirmar Exclusao");
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextWrapped("Deseja mesmo excluir a Cadeira ID: %d?", ctx.cadeiraSelecionadaID);
        ImGui::Spacing();

        // --- BUFFER DE SINALIZACAO DE IMPACTO NO BANCO ---
        static char bufferAvisoExclusao[320] = "";
        snprintf(bufferAvisoExclusao, sizeof(bufferAvisoExclusao),
                 "ATENCAO: Ao excluir a Cadeira ID %d, todos os agendamentos e TODO o historico "
                 "de lucro/faturamento vinculados a ela serao apagados PERMANENTEMENTE do banco de dados!",
                 ctx.cadeiraSelecionadaID);

        float altAviso = isMobileModal ? 112.0f : 86.0f;

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.45f, 0.08f, 0.08f, 0.55f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.95f, 0.30f, 0.30f, 0.85f));
        ImGui::BeginChild("##BufferAvisoExclusao", ImVec2(-FLT_MIN, altAviso), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "ALERTA DE EXCLUSAO DEFINITIVA:");
        ImGui::TextWrapped("%s", bufferAvisoExclusao);
        ImGui::EndChild();
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::TextWrapped("Insira a senha da sua conta CRM para confirmar:");

        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputText("##inputDelPass", ctx.senhaExclusao, IM_ARRAYSIZE(ctx.senhaExclusao), ImGuiInputTextFlags_Password);

        if (!ctx.erroSenhaExclusao.empty())
        {
            ImGui::TextColored(ImVec4(1.0f, 0.25f, 0.25f, 1.0f), "%s", ctx.erroSenhaExclusao.c_str());
        }

        ImGui::Spacing();
        ImGui::Spacing();

        float btnW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.18f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.90f, 0.22f, 0.22f, 1.0f));
        if (ImGui::Button("Confirmar Exclusao##btnConfirmDel", ImVec2(btnW, 36.0f)))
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
        if (ImGui::Button("Cancelar##btnCancelDel", ImVec2(btnW, 36.0f)))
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
        ImGui::OpenPopup("Gerenciar Agenda###ModalGerenciarCadeiraUnico");
        ctx.modalGerenciar = false;
    }

    // --- 1. DETECÇÃO DE TELA (MOBILE VS DESKTOP) ---
    ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    bool isMobile = (displaySize.x < 680.0f);

    float modalW = isMobile ? (displaySize.x * 0.96f) : (std::min)(900.0f, displaySize.x * 0.92f);
    float modalH = isMobile ? (displaySize.y * 0.92f) : (std::min)(730.0f, displaySize.y * 0.90f);

    ImGui::SetNextWindowSize(ImVec2(modalW, modalH), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    ImDrawList *draw_list = ImGui::GetBackgroundDrawList();
    draw_list->AddRectFilled(ImVec2(0, 0), displaySize, IM_COL32(0, 0, 0, 175));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(isMobile ? 12.0f : 18.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);

    if (ImGui::BeginPopupModal("Gerenciar Agenda###ModalGerenciarCadeiraUnico", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize))
    {
        float availW = ImGui::GetContentRegionAvail().x;
        float btnH = isMobile ? 38.0f : 34.0f;
        float spacing = ImGui::GetStyle().ItemSpacing.x;

        static bool expandirFormNovoAgend = true;

        // --- CÁLCULO DE DATAS DA SEMANA ATUAL ---
        time_t agora = time(0);
        tm *ltm = localtime(&agora);

        char bufferDataHoje[11];
        snprintf(bufferDataHoje, sizeof(bufferDataHoje), "%04d-%02d-%02d", 1900 + ltm->tm_year, 1 + ltm->tm_mon, ltm->tm_mday);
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
            snprintf(datasPuras[i], sizeof(datasPuras[i]), "%04d-%02d-%02d", 1900 + ltmDia->tm_year, 1 + ltmDia->tm_mon, ltmDia->tm_mday);

            std::string dataStrLoop = datasPuras[i];
            int wday = ltmDia->tm_wday;
            std::string rotuloDia = dataStrLoop + " (" + nomesDiasSemana[wday] + ")";

            if (dataStrLoop < dataHojeStr)
                rotuloDia += isMobile ? " [Passado]" : " (X - Passado)";
            else if (dataStrLoop == dataHojeStr)
                rotuloDia += isMobile ? " [HOJE]" : " (Hoje - Atencao!)";
            else
                rotuloDia += isMobile ? " [Livre]" : " (Disponivel)";

            snprintf(diasVetorStr[i], sizeof(diasVetorStr[i]), "%s", rotuloDia.c_str());
            diasArr[i] = diasVetorStr[i];
        }

        // =========================================================================
        // 1. BARRA SUPERIOR DE NAVEGAÇÃO (RESPONSIVA)
        // =========================================================================
        if (isMobile)
        {
            float topBtnW = (availW - spacing) * 0.5f;
            if (BotaoCancelar("← Voltar", ImVec2(topBtnW, btnH)))
            {
                ctx.mostrandoHistorico = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.45f, 0.72f, 1.0f));
            if (ImGui::Button(ctx.mostrandoHistorico ? "📅 Ver Agenda##btnHist" : "📜 Histórico##btnHist", ImVec2(topBtnW, btnH)))
            {
                if (!ctx.mostrandoHistorico)
                    CarregarHistoricoCadeira(db, ctx.usuarioLogadoId, ctx.cadeiraSelecionadaID, 30);
                ctx.mostrandoHistorico = !ctx.mostrandoHistorico;
            }
            ImGui::PopStyleColor();
        }
        else
        {
            if (BotaoCancelar("← Voltar / Fechar", ImVec2(165, btnH)))
            {
                ctx.mostrandoHistorico = false;
                ImGui::CloseCurrentPopup();
            }

            float larguraBotaoHistorico = 225.0f;
            ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - larguraBotaoHistorico);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.45f, 0.72f, 1.0f));
            if (ImGui::Button(ctx.mostrandoHistorico ? "📅 Ver Agenda Atual##btnHist" : "📜 Ver Histórico de Serviços##btnHist", ImVec2(larguraBotaoHistorico, btnH)))
            {
                if (!ctx.mostrandoHistorico)
                    CarregarHistoricoCadeira(db, ctx.usuarioLogadoId, ctx.cadeiraSelecionadaID, 30);
                ctx.mostrandoHistorico = !ctx.mostrandoHistorico;
            }
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // =========================================================================
        // MODO A: HISTÓRICO DE SERVIÇOS CONCLUÍDOS DA CADEIRA
        // =========================================================================
        if (ctx.mostrandoHistorico)
        {
            ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "📜 HISTÓRICO DE SERVIÇOS - CADEIRA #%d", ctx.cadeiraSelecionadaID);
            ImGui::Spacing();

            // KPIs do Histórico
            float kpiW = availW; // Ocupa 100% da largura já que agora é um card só
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);

            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.11f, 0.20f, 0.14f, 1.0f));
            // Altura ajustada para 64.0f para comportar as 2 linhas + padding da borda sem cortar o valor
            ImGui::BeginChild("CardHistHoje", ImVec2(kpiW, 64.0f), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::TextDisabled("Faturamento Hoje:");
            ImGui::TextColored(ImVec4(0.25f, 1.0f, 0.45f, 1.0f), "R$ %.2f", faturamentoDiarioCadeira);
            ImGui::EndChild();
            ImGui::PopStyleColor();

            ImGui::PopStyleVar();

            static int opcaoPeriodo = 0;
            const char *periodos[] = {
                "Últimos 30 dias",
                "Últimos 90 dias"};

            static char filtroHistorico[64] = "";

            if (isMobile)
            {
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##PeriodoHist", &opcaoPeriodo, periodos, IM_ARRAYSIZE(periodos)))
                {
                    int diasFiltro = (opcaoPeriodo == 0) ? 30 : (opcaoPeriodo == 1) ? 90
                                                                                    : 0;
                    CarregarHistoricoCadeira(db, ctx.usuarioLogadoId, ctx.cadeiraSelecionadaID, diasFiltro);
                }
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputTextWithHint("##BuscarCliHist", "🔍 Buscar cliente ou serviço...", filtroHistorico, IM_ARRAYSIZE(filtroHistorico));
            }
            else
            {
                ImGui::SetNextItemWidth(185.0f);
                if (ImGui::Combo("##PeriodoHist", &opcaoPeriodo, periodos, IM_ARRAYSIZE(periodos)))
                {
                    int diasFiltro = (opcaoPeriodo == 0) ? 30 : (opcaoPeriodo == 1) ? 90
                                                                                    : 0;
                    CarregarHistoricoCadeira(db, ctx.usuarioLogadoId, ctx.cadeiraSelecionadaID, diasFiltro);
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(availW - 193.0f);
                ImGui::InputTextWithHint("##BuscarCliHist", "🔍 Buscar cliente ou serviço...", filtroHistorico, IM_ARRAYSIZE(filtroHistorico));
            }

            ImGui::Spacing();
            float altHist = ImGui::GetContentRegionAvail().y;
            if (altHist < 160.0f)
                altHist = 160.0f;

            if (isMobile)
            {
                // Renderiza os cards direto no fluxo do modal (sem scroll duplo)
                float innerW = availW;
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);

                for (size_t idx = 0; idx < listaHistoricoCadeira.size(); idx++)
                {
                    const auto &item = listaHistoricoCadeira[idx];

                    if (filtroHistorico[0] != '\0')
                    {
                        std::string busca = filtroHistorico;
                        if (item.cliente.find(busca) == std::string::npos && item.servico.find(busca) == std::string::npos)
                            continue;
                    }

                    std::string servicoLimpo = item.servico;
                    size_t posTel = servicoLimpo.find(" - Tel:");
                    if (posTel != std::string::npos)
                        servicoLimpo = servicoLimpo.substr(0, posTel);

                    std::string cardHistId = "CardH_" + std::to_string(idx);
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.14f, 0.16f, 0.20f, 1.0f));

                    // ImGuiWindowFlags_NoScrollWithMouse repassa 100% da rolagem para o modal
                    if (ImGui::BeginChild(cardHistId.c_str(), ImVec2(innerW, 58.0f), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
                    {
                        float cW = ImGui::GetContentRegionAvail().x;
                        ImGui::TextColored(ImVec4(0.95f, 0.96f, 0.98f, 1.0f), "%s", item.cliente.c_str());
                        ImGui::SameLine(cW - 82.0f);
                        ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.50f, 1.0f), "R$ %.2f", item.valor);

                        ImGui::TextDisabled("%s • %s", servicoLimpo.c_str(), item.data.c_str());
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                    ImGui::Spacing();
                }

                ImGui::PopStyleVar();
            }
            else
            {
                // Tabela no Desktop
                if (ImGui::BeginTable("TabelaHistoricoCadeiraUnica", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(availW, altHist)))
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
                                continue;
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
            }
        }
        // =========================================================================
        // MODO B: AGENDA ATUAL E NOVO AGENDAMENTO
        // =========================================================================
        else
        {
            ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "📅 AGENDA - CADEIRA / ESTAÇÃO #%d", ctx.cadeiraSelecionadaID);

            if (isMobile)
            {
                ImGui::Spacing();
                if (ImGui::Button(expandirFormNovoAgend ? "▾ Ocultar Novo Agendamento" : "▸ + Novo Agendamento", ImVec2(-FLT_MIN, 34.0f)))
                {
                    expandirFormNovoAgend = !expandirFormNovoAgend;
                }
            }

            ImGui::Spacing();

            // ---------------------------------------------------------------------
            // CARD DO FORMULÁRIO DE NOVO AGENDAMENTO
            // ---------------------------------------------------------------------
            if (!isMobile || expandirFormNovoAgend)
            {
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.15f, 0.18f, 1.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);

                float formCardH = isMobile ? 385.0f : 310.0f;
                if (ImGui::BeginChild("CardNovoAgendamento", ImVec2(availW, formCardH), true))
                {
                    ImGui::TextColored(ImVec4(0.4f, 0.85f, 1.0f, 1.0f), "✨ Novo Agendamento / Cadastro Rápido");
                    ImGui::Spacing();

                    // Botões rápidos de serviço (com quebra de linha automática para não estourar no celular)
                    RenderizarBotoesRapidosServico(db, ctx.usuarioLogadoId, ctx.obsServico, sizeof(ctx.obsServico), &ctx.valorServico);
                    ImGui::Spacing();

                    const char *horasArr[] = {"08", "09", "10", "11", "12", "13", "14", "15", "16", "17", "18", "19", "20"};
                    const char *minsArr[] = {"00", "30"};

                    if (isMobile)
                    {
                        float innerCardW = ImGui::GetContentRegionAvail().x;
                        float halfW = (innerCardW - spacing) * 0.5f;

                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::InputTextWithHint("##inputCli", "👤 Nome do Cliente *", ctx.nomeCliente, IM_ARRAYSIZE(ctx.nomeCliente));

                        ImGui::SetNextItemWidth(halfW);
                        ImGui::InputTextWithHint("##inputTel", "📱 Telefone", ctx.telefoneCliente, IM_ARRAYSIZE(ctx.telefoneCliente));
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(halfW);
                        ImGui::InputFloat("##inputVal", &ctx.valorServico, 0.0f, 0.0f, "R$ %.2f");

                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::InputTextWithHint("##inputObs", "✂️ Serviço / Observação...", ctx.obsServico, IM_ARRAYSIZE(ctx.obsServico));

                        // Data e Horário Proporcionais à Largura do Celular
                        float wData = innerCardW * 0.54f;
                        float wHora = (innerCardW - wData - spacing * 2.0f) * 0.5f;

                        ImGui::SetNextItemWidth(wData);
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
                        ImGui::SetNextItemWidth(wHora);
                        ImGui::Combo("##horaCombo", &ctx.horaIndex, horasArr, IM_ARRAYSIZE(horasArr));

                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(wHora);
                        ImGui::Combo("##minCombo", &ctx.minIndex, minsArr, IM_ARRAYSIZE(minsArr));
                    }
                    else
                    {
                        if (ImGui::BeginTable("TabelaFormularioCadastro", 2, ImGuiTableFlags_SizingFixedFit, ImVec2(0, 0)))
                        {
                            ImGui::TableSetupColumn("Rotulo", ImGuiTableColumnFlags_WidthFixed, 155.0f);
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
                            ImGui::SetNextItemWidth(65.0f);
                            ImGui::Combo("##horaCombo", &ctx.horaIndex, horasArr, IM_ARRAYSIZE(horasArr));

                            ImGui::SameLine();
                            ImGui::AlignTextToFramePadding();
                            ImGui::Text(":");
                            ImGui::SameLine();

                            ImGui::SetNextItemWidth(65.0f);
                            ImGui::Combo("##minCombo", &ctx.minIndex, minsArr, IM_ARRAYSIZE(minsArr));

                            ImGui::EndTable();
                        }
                    }

                    ImGui::Spacing();
                    if (BotaoSucesso("✅ Confirmar Agendamento##btnSalvarAgend", ImVec2(-FLT_MIN, btnH)))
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
                                std::string horaSelecionada = std::string(horasArr[ctx.horaIndex]) + ":" + std::string(minsArr[ctx.minIndex]);
                                std::string dataHoraCompleta = dataSelecionada + " " + horaSelecionada + ":00";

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
                                    sqlite3_stmt *stmt = nullptr;
                                    if (sqlite3_prepare_v2(db, sqlInsert, -1, &stmt, nullptr) == SQLITE_OK)
                                    {
                                        sqlite3_bind_int(stmt, 1, ctx.usuarioLogadoId);
                                        sqlite3_bind_int(stmt, 2, ctx.cadeiraSelecionadaID);
                                        sqlite3_bind_text(stmt, 3, ctx.nomeCliente, -1, SQLITE_TRANSIENT);
                                        std::string servicoCompleto = std::string(ctx.obsServico);
                                        if (strlen(ctx.telefoneCliente) > 0)
                                            servicoCompleto += " - Tel: " + std::string(ctx.telefoneCliente);

                                        sqlite3_bind_text(stmt, 4, servicoCompleto.c_str(), -1, SQLITE_TRANSIENT);
                                        sqlite3_bind_double(stmt, 5, (double)ctx.valorServico);
                                        sqlite3_bind_text(stmt, 6, dataHoraCompleta.c_str(), -1, SQLITE_TRANSIENT);

                                        sqlite3_step(stmt);
                                        sqlite3_finalize(stmt);

                                        memset(ctx.nomeCliente, 0, sizeof(ctx.nomeCliente));
                                        memset(ctx.telefoneCliente, 0, sizeof(ctx.telefoneCliente));
                                        memset(ctx.obsServico, 0, sizeof(ctx.obsServico));
                                        ctx.valorServico = 0.0f;
                                        ctx.mensagemErroConflito = "";
                                        if (isMobile)
                                            expandirFormNovoAgend = false;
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
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
            }

            if (!ctx.mensagemErroConflito.empty())
            {
                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 100, 100, 255));
                ImGui::TextWrapped("⚠️ %s", ctx.mensagemErroConflito.c_str());
                ImGui::PopStyleColor();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // ---------------------------------------------------------------------
            // FILTROS DE PERÍODO (BOTÕES PILL NO CELULAR / RADIO NO DESKTOP)
            // ---------------------------------------------------------------------
            if (isMobile)
            {
                float fBtnW = (availW - spacing * 2.0f) / 3.0f;
                const char *nomesFiltro[3] = {"Hoje", "7 Dias", "Todos"};
                for (int f = 0; f < 3; f++)
                {
                    if (f > 0)
                        ImGui::SameLine();
                    bool ativo = (ctx.filtroAgenda == f);
                    ImGui::PushStyleColor(ImGuiCol_Button, ativo ? ImVec4(0.20f, 0.55f, 0.85f, 1.0f) : ImVec4(0.18f, 0.20f, 0.24f, 1.0f));
                    if (ImGui::Button(nomesFiltro[f], ImVec2(fBtnW, 30.0f)))
                        ctx.filtroAgenda = f;
                    ImGui::PopStyleColor();
                }
            }
            else
            {
                ImGui::Text("Filtrar:");
                ImGui::SameLine();
                ImGui::RadioButton("Apenas Hoje##f0", &ctx.filtroAgenda, 0);
                ImGui::SameLine();
                ImGui::RadioButton("Próximos 7 Dias##f1", &ctx.filtroAgenda, 1);
                ImGui::SameLine();
                ImGui::RadioButton("Mostrar Todos##f2", &ctx.filtroAgenda, 2);

                ImGui::SameLine(availW - 340.0f);
                ImVec2 tamBloco(12, 12);
                ImGui::ColorButton("##cHoje", ImVec4(0.2f, 0.9f, 0.2f, 1.0f), ImGuiColorEditFlags_NoTooltip, tamBloco);
                ImGui::SameLine();
                ImGui::Text("Hoje");
                ImGui::SameLine(0, 12);
                ImGui::ColorButton("##cProx", ImVec4(0.9f, 0.9f, 0.2f, 1.0f), ImGuiColorEditFlags_NoTooltip, tamBloco);
                ImGui::SameLine();
                ImGui::Text("1-3d");
                ImGui::SameLine(0, 12);
                ImGui::ColorButton("##cDist", ImVec4(0.9f, 0.3f, 0.3f, 1.0f), ImGuiColorEditFlags_NoTooltip, tamBloco);
                ImGui::SameLine();
                ImGui::Text("4d+");
                ImGui::SameLine(0, 12);
                ImGui::ColorButton("##cPass", ImVec4(0.6f, 0.6f, 0.6f, 1.0f), ImGuiColorEditFlags_NoTooltip, tamBloco);
                ImGui::SameLine();
                ImGui::Text("Passado");
            }

            ImGui::Spacing();

            // ---------------------------------------------------------------------
            // CARREGAMENTO BLINDADO DOS AGENDAMENTOS (PREPARED STATEMENT)
            // ---------------------------------------------------------------------
            struct AgendamentoRow
            {
                int id;
                std::string cliente;
                std::string servico;
                double valor;
                std::string dataHora;
                ImVec4 cor;
            };
            std::vector<AgendamentoRow> listaAgendamentos;
            float lucroTotalCadeira = 0.0f;

            std::string sqlAgend = "SELECT id, cliente_nome, servico, valor, data_hora FROM agendamentos "
                                   "WHERE usuario_id = ? AND barbeiro_id = ? ";

            if (ctx.filtroAgenda == 0)
                sqlAgend += "AND substr(data_hora, 1, 10) = ? ";
            else if (ctx.filtroAgenda == 1)
                sqlAgend += "AND data_hora >= ? AND data_hora <= ? ";

            sqlAgend += "ORDER BY data_hora ASC;";

            sqlite3_stmt *stmtAgend = nullptr;
            if (sqlite3_prepare_v2(db, sqlAgend.c_str(), -1, &stmtAgend, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_int(stmtAgend, 1, ctx.usuarioLogadoId);
                sqlite3_bind_int(stmtAgend, 2, ctx.cadeiraSelecionadaID);

                if (ctx.filtroAgenda == 0)
                {
                    sqlite3_bind_text(stmtAgend, 3, dataHojeStr.c_str(), -1, SQLITE_TRANSIENT);
                }
                else if (ctx.filtroAgenda == 1)
                {
                    std::string inicioSem = std::string(datasPuras[0]) + " 00:00:00";
                    std::string fimSem = std::string(datasPuras[6]) + " 23:59:59";
                    sqlite3_bind_text(stmtAgend, 3, inicioSem.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(stmtAgend, 4, fimSem.c_str(), -1, SQLITE_TRANSIENT);
                }

                while (sqlite3_step(stmtAgend) == SQLITE_ROW)
                {
                    AgendamentoRow row;
                    row.id = sqlite3_column_int(stmtAgend, 0);
                    const unsigned char *cli = sqlite3_column_text(stmtAgend, 1);
                    const unsigned char *srv = sqlite3_column_text(stmtAgend, 2);
                    row.valor = sqlite3_column_double(stmtAgend, 3);
                    const unsigned char *dh = sqlite3_column_text(stmtAgend, 4);

                    row.cliente = cli ? (const char *)cli : "";
                    row.servico = srv ? (const char *)srv : "";
                    row.dataHora = dh ? (const char *)dh : "";

                    lucroTotalCadeira += (float)row.valor;

                    std::string dataStr = (row.dataHora.size() >= 10) ? row.dataHora.substr(0, 10) : "";
                    row.cor = ImVec4(0.8f, 0.8f, 0.8f, 1.0f);

                    if (dataStr < dataHojeStr)
                        row.cor = ImVec4(0.6f, 0.6f, 0.6f, 1.0f);
                    else if (dataStr == dataHojeStr)
                        row.cor = ImVec4(0.25f, 0.95f, 0.45f, 1.0f);
                    else if (dataStr.size() == 10)
                    {
                        int anoH = 0, mesH = 0, diaH = 0, anoD = 0, mesD = 0, diaD = 0;
                        sscanf(dataHojeStr.c_str(), "%d-%d-%d", &anoH, &mesH, &diaH);
                        sscanf(dataStr.c_str(), "%d-%d-%d", &anoD, &mesD, &diaD);
                        long diasDif = (anoD * 365 + mesD * 31 + diaD) - (anoH * 365 + mesH * 31 + diaH);

                        if (diasDif >= 1 && diasDif <= 3)
                            row.cor = ImVec4(0.95f, 0.88f, 0.25f, 1.0f);
                        else if (diasDif > 3)
                            row.cor = ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
                    }

                    listaAgendamentos.push_back(row);
                }
                sqlite3_finalize(stmtAgend);
            }

            int idParaConcluir = -1;
            int idParaExcluir = -1;
            std::string clienteConcluir = "";
            std::string servicoConcluir = "";
            double valorConcluir = 0.0;
            std::string dataHoraConcluir = "";

            float altLista = ImGui::GetContentRegionAvail().y - 32.0f;
            if (altLista < 140.0f)
                altLista = 140.0f;

            // ---------------------------------------------------------------------
            // RENDERIZAÇÃO: CARDS NO CELULAR / TABELA NO DESKTOP
            // ---------------------------------------------------------------------
            if (isMobile)
            {
                float innerW = availW;
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);

                for (const auto &ag : listaAgendamentos)
                {
                    std::string cardId = "CardAgendItem_" + std::to_string(ag.id);
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.14f, 0.16f, 0.20f, 1.0f));

                    // Card compacto (98px) sem scroll interno
                    if (ImGui::BeginChild(cardId.c_str(), ImVec2(innerW, 98.0f), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
                    {
                        float cW = ImGui::GetContentRegionAvail().x;

                        ImGui::TextColored(ImVec4(0.96f, 0.97f, 1.0f, 1.0f), "👤 %s", ag.cliente.c_str());
                        ImGui::SameLine(cW - 82.0f);
                        ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.50f, 1.0f), "R$ %.2f", ag.valor);

                        ImGui::TextColored(ag.cor, "🕒 %s", ag.dataHora.c_str());
                        ImGui::SameLine(0, 8);
                        ImGui::TextDisabled("| %s", ag.servico.c_str());

                        ImGui::Spacing();

                        float actBtnW = (cW - spacing) * 0.5f;
                        if (BotaoSucesso("✅ Feito##btnFeitoM", ImVec2(actBtnW, 30.0f)))
                        {
                            idParaConcluir = ag.id;
                            clienteConcluir = ag.cliente;
                            servicoConcluir = ag.servico;
                            valorConcluir = ag.valor;
                            dataHoraConcluir = !ag.dataHora.empty() ? ag.dataHora : dataHojeStr;
                        }
                        ImGui::SameLine();
                        if (BotaoCancelar("🗑️ Excluir##btnDelM", ImVec2(actBtnW, 30.0f)))
                        {
                            idParaExcluir = ag.id;
                        }
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                    ImGui::Spacing();
                }

                ImGui::PopStyleVar();
            }
            else
            {
                if (ImGui::BeginTable("TabelaAgendamentos", 5, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(availW, altLista)))
                {
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableSetupColumn("Cliente", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("Telefone / Obs", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("Valor", ImGuiTableColumnFlags_WidthFixed, 85.0f);
                    ImGui::TableSetupColumn("Data/Hora", ImGuiTableColumnFlags_WidthFixed, 145.0f);
                    ImGui::TableSetupColumn("Ações", ImGuiTableColumnFlags_WidthFixed, 145.0f);
                    ImGui::TableHeadersRow();

                    for (const auto &ag : listaAgendamentos)
                    {
                        ImGui::TableNextRow();
                        ImGui::PushID(ag.id);

                        ImGui::TableSetColumnIndex(0);
                        ImGui::TextUnformatted(ag.cliente.c_str());

                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(ag.servico.c_str());

                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "R$ %.2f", ag.valor);

                        ImGui::TableSetColumnIndex(3);
                        ImGui::TextColored(ag.cor, "%s", ag.dataHora.c_str());

                        ImGui::TableSetColumnIndex(4);
                        if (BotaoSucesso("Feito##btnFeito", ImVec2(62, 24)))
                        {
                            idParaConcluir = ag.id;
                            clienteConcluir = ag.cliente;
                            servicoConcluir = ag.servico;
                            valorConcluir = ag.valor;
                            dataHoraConcluir = !ag.dataHora.empty() ? ag.dataHora : dataHojeStr;
                        }

                        ImGui::SameLine();

                        if (BotaoCancelar("Excluir##btnDel", ImVec2(66, 24)))
                        {
                            idParaExcluir = ag.id;
                        }

                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
            }

            // ---------------------------------------------------------------------
            // PROCESSAMENTO SEGURO DE CONCLUSÃO / EXCLUSÃO (PREPARED STATEMENTS)
            // ---------------------------------------------------------------------
            if (idParaConcluir != -1 && db != nullptr)
            {
                const char *sqlInsereHist = "INSERT INTO faturamento_historico (usuario_id, barbeiro_id, cliente, servico, valor, data, tipo) VALUES (?, ?, ?, ?, ?, ?, 'Servico');";
                sqlite3_stmt *stmtHistIns = nullptr;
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

                const char *sqlDel = "DELETE FROM agendamentos WHERE id = ? AND usuario_id = ?;";
                sqlite3_stmt *stmtDel = nullptr;
                if (sqlite3_prepare_v2(db, sqlDel, -1, &stmtDel, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmtDel, 1, idParaConcluir);
                    sqlite3_bind_int(stmtDel, 2, ctx.usuarioLogadoId);
                    sqlite3_step(stmtDel);
                    sqlite3_finalize(stmtDel);
                }

                CarregarHistoricoCadeira(db, ctx.usuarioLogadoId, ctx.cadeiraSelecionadaID, 30);
            }

            if (idParaExcluir != -1 && db != nullptr)
            {
                const char *sqlDelAgend = "DELETE FROM agendamentos WHERE id = ? AND usuario_id = ?;";
                sqlite3_stmt *stmtDelAg = nullptr;
                if (sqlite3_prepare_v2(db, sqlDelAgend, -1, &stmtDelAg, nullptr) == SQLITE_OK)
                {
                    sqlite3_bind_int(stmtDelAg, 1, idParaExcluir);
                    sqlite3_bind_int(stmtDelAg, 2, ctx.usuarioLogadoId);
                    sqlite3_step(stmtDelAg);
                    sqlite3_finalize(stmtDelAg);
                }
            }

            // Rodapé Totalizador
            ImGui::Spacing();
            ImGui::Text("Total Previsto no Filtro:");
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.25f, 1.0f, 0.45f, 1.0f), "R$ %.2f", lucroTotalCadeira);
        }

        ImGui::EndPopup();
    }

    ImGui::PopStyleVar(2);
}

void RenderizarModalAdicionarFoto(sqlite3 *db)
{
    if (!ctx.modalAdicionarFoto)
        return;

    ImGui::OpenPopup("Alterar Foto do Barbeiro##modalFoto");

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    float telaW = ImGui::GetIO().DisplaySize.x;
    float modalW = (telaW < 420.0f) ? (telaW - 24.0f) : 400.0f;

    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(modalW, 0.0f), ImGuiCond_Always);

    if (ImGui::BeginPopupModal("Alterar Foto do Barbeiro##modalFoto", &ctx.modalAdicionarFoto, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        ImGui::TextWrapped("Informe o caminho ou selecione a imagem do barbeiro:");
        ImGui::Spacing();

        float btnProcurarW = 95.0f;
        float inputW = ImGui::GetContentRegionAvail().x - btnProcurarW - ImGui::GetStyle().ItemSpacing.x;
        if (inputW < 100.0f)
            inputW = 100.0f;

        ImGui::SetNextItemWidth(inputW);
        ImGui::InputText("##caminhoFotoInput", ctx.caminhoFotoInput, sizeof(ctx.caminhoFotoInput));

        ImGui::SameLine();

        // Botão para abrir o seletor de arquivos do Windows
        if (ImGui::Button("Procurar...##btnArquivo", ImVec2(btnProcurarW, 0.0f)))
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

        float btnW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;

        // Botão Salvar
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.6f, 0.3f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.3f, 0.7f, 0.4f, 1.0f));
        if (ImGui::Button("Salvar Foto", ImVec2(btnW, 36.0f)))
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
        if (ImGui::Button("Cancelar", ImVec2(btnW, 36.0f)))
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