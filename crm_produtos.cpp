#include "crm_produtos.h"
#include "banco.h"
#include "imgui.h"
#include "telas.h"
#include <cstring>
#include <cfloat>
#include <algorithm>

// Variáveis globais mantidas para compatibilidade com o linker
int itemParaExcluirID = 0;
bool dispararModalExcluirEstoque = false;
int g_idEstoqueExcluirModal = -1;

// =============================================================================
// FUNÇÃO ÚNICA E ROBUSTA DE INICIALIZAÇÃO / INTEGRIDADE DO BANCO DE ESTOQUE
// =============================================================================
static void GarantirSchemaEstoqueRobusto(sqlite3 *dbConn)
{
    static bool schemaVerificado = false;
    if (!dbConn || schemaVerificado)
        return;

    const char *sqlInit =
        "CREATE TABLE IF NOT EXISTS estoque_barbearia ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "usuario_id INTEGER NOT NULL, "
        "nome TEXT NOT NULL, "
        "tipo TEXT DEFAULT 'Produto', "
        "custo REAL DEFAULT 0.0, "
        "venda REAL DEFAULT 0.0, "
        "estoque INTEGER DEFAULT 0, "
        "ativo INTEGER DEFAULT 1);"
        "CREATE TABLE IF NOT EXISTS historico_vendas ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "item_id INTEGER NOT NULL, "
        "quantidade INTEGER NOT NULL, "
        "lucro_total REAL DEFAULT 0.0, "
        "data_venda DATETIME DEFAULT CURRENT_TIMESTAMP);"
        "CREATE INDEX IF NOT EXISTS idx_estoque_usuario ON estoque_barbearia(usuario_id, ativo);"
        "CREATE INDEX IF NOT EXISTS idx_hist_vendas_item ON historico_vendas(item_id);";

    sqlite3_exec(dbConn, sqlInit, nullptr, nullptr, nullptr);
    sqlite3_exec(dbConn, "ALTER TABLE estoque_barbearia ADD COLUMN ativo INTEGER DEFAULT 1;", nullptr, nullptr, nullptr);
    sqlite3_exec(dbConn, "UPDATE estoque_barbearia SET estoque = 0 WHERE estoque < 0;", nullptr, nullptr, nullptr);

    schemaVerificado = true;
}

// =============================================================================
// FUNÇÕES DE BACKEND UNIFICADAS NA TABELA OFICIAL (estoque_barbearia)
// =============================================================================
bool cadastrarProdutoNegocio(int donoId, const ProdutoServico &produto, std::string &mensagemErro)
{
    if (!db)
    {
        mensagemErro = "Banco de dados nao inicializado.";
        return false;
    }
    GarantirSchemaEstoqueRobusto(db);

    if (produto.nome.empty())
    {
        mensagemErro = "O nome do item nao pode ficar vazio.";
        return false;
    }

    std::string tipoNorm = (produto.tipo == "servico" || produto.tipo == "Servico") ? "Servico" : "Produto";

    sqlite3_stmt *stmt = nullptr;
    const char *sql = "INSERT INTO estoque_barbearia (usuario_id, nome, tipo, custo, venda, estoque, ativo) "
                      "VALUES (?, ?, ?, ?, ?, ?, ?);";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        mensagemErro = "Erro interno ao preparar cadastro.";
        return false;
    }

    sqlite3_bind_int(stmt, 1, donoId);
    sqlite3_bind_text(stmt, 2, produto.nome.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, tipoNorm.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 4, produto.precoCusto);
    sqlite3_bind_double(stmt, 5, produto.precoVenda);
    sqlite3_bind_int(stmt, 6, (std::max)(0, produto.estoqueAtual));
    sqlite3_bind_int(stmt, 7, produto.ativo ? 1 : 0);

    bool sucesso = (sqlite3_step(stmt) == SQLITE_DONE);
    if (!sucesso)
        mensagemErro = "Falha ao salvar item no banco de dados.";

    sqlite3_finalize(stmt);
    return sucesso;
}

std::vector<ProdutoServico> listarProdutosDoNegocio(int donoId)
{
    std::vector<ProdutoServico> lista;
    if (!db)
        return lista;
    GarantirSchemaEstoqueRobusto(db);

    sqlite3_stmt *stmt = nullptr;
    const char *sql = "SELECT id, nome, tipo, custo, venda, estoque, ativo "
                      "FROM estoque_barbearia WHERE usuario_id = ? AND (ativo = 1 OR ativo IS NULL) ORDER BY nome ASC;";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int(stmt, 1, donoId);
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            ProdutoServico p;
            p.id = sqlite3_column_int(stmt, 0);
            const unsigned char *nomeDb = sqlite3_column_text(stmt, 1);
            const unsigned char *tipoDb = sqlite3_column_text(stmt, 2);

            p.nome = nomeDb ? reinterpret_cast<const char *>(nomeDb) : "";
            p.tipo = tipoDb ? reinterpret_cast<const char *>(tipoDb) : "Produto";
            p.precoCusto = sqlite3_column_double(stmt, 3);
            p.precoVenda = sqlite3_column_double(stmt, 4);
            p.estoqueAtual = sqlite3_column_int(stmt, 5);
            p.ativo = sqlite3_column_int(stmt, 6) != 0;
            p.estoqueMinimo = 3;
            lista.push_back(p);
        }
        sqlite3_finalize(stmt);
    }
    return lista;
}

bool atualizarEstoqueProduto(int donoId, int produtoId, int novoEstoque)
{
    if (!db)
        return false;
    sqlite3_stmt *stmt = nullptr;
    const char *sql = "UPDATE estoque_barbearia SET estoque = ? WHERE id = ? AND usuario_id = ?;";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return false;

    sqlite3_bind_int(stmt, 1, (std::max)(0, novoEstoque));
    sqlite3_bind_int(stmt, 2, produtoId);
    sqlite3_bind_int(stmt, 3, donoId);

    bool sucesso = (sqlite3_step(stmt) == SQLITE_DONE) && (sqlite3_changes(db) > 0);
    sqlite3_finalize(stmt);
    return sucesso;
}

bool atualizarProdutoDoNegocio(int donoId, const ProdutoServico &produto)
{
    if (!db)
        return false;
    sqlite3_stmt *stmt = nullptr;
    const char *sql = "UPDATE estoque_barbearia SET nome = ?, custo = ?, venda = ?, ativo = ? "
                      "WHERE id = ? AND usuario_id = ?;";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return false;

    sqlite3_bind_text(stmt, 1, produto.nome.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 2, produto.precoCusto);
    sqlite3_bind_double(stmt, 3, produto.precoVenda);
    sqlite3_bind_int(stmt, 4, produto.ativo ? 1 : 0);
    sqlite3_bind_int(stmt, 5, produto.id);
    sqlite3_bind_int(stmt, 6, donoId);

    bool sucesso = (sqlite3_step(stmt) == SQLITE_DONE) && (sqlite3_changes(db) > 0);
    sqlite3_finalize(stmt);
    return sucesso;
}

bool deletarProdutoDoNegocio(int donoId, int produtoId)
{
    if (!db)
        return false;
    sqlite3_stmt *stmt = nullptr;
    const char *sql = "UPDATE estoque_barbearia SET ativo = 0 WHERE id = ? AND usuario_id = ?;";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return false;

    sqlite3_bind_int(stmt, 1, produtoId);
    sqlite3_bind_int(stmt, 2, donoId);

    bool sucesso = (sqlite3_step(stmt) == SQLITE_DONE) && (sqlite3_changes(db) > 0);
    sqlite3_finalize(stmt);
    return sucesso;
}

std::vector<ProdutoServico> listarTodosProdutosGeral(sqlite3 *dbConn)
{
    std::vector<ProdutoServico> lista;
    sqlite3 *dbAtivo = (dbConn != nullptr) ? dbConn : db;
    if (!dbAtivo)
        return lista;

    sqlite3_stmt *stmt = nullptr;
    const char *sql = "SELECT id, nome, tipo, custo, venda, estoque, ativo FROM estoque_barbearia WHERE ativo = 1 ORDER BY nome ASC;";

    if (sqlite3_prepare_v2(dbAtivo, sql, -1, &stmt, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            ProdutoServico p;
            p.id = sqlite3_column_int(stmt, 0);
            const unsigned char *nomeDb = sqlite3_column_text(stmt, 1);
            const unsigned char *tipoDb = sqlite3_column_text(stmt, 2);

            p.nome = nomeDb ? reinterpret_cast<const char *>(nomeDb) : "";
            p.tipo = tipoDb ? reinterpret_cast<const char *>(tipoDb) : "Produto";
            p.precoCusto = sqlite3_column_double(stmt, 3);
            p.precoVenda = sqlite3_column_double(stmt, 4);
            p.estoqueAtual = sqlite3_column_int(stmt, 5);
            p.ativo = sqlite3_column_int(stmt, 6) != 0;
            lista.push_back(p);
        }
        sqlite3_finalize(stmt);
    }
    return lista;
}

// =============================================================================
// INTERFACE RESPONSIVA (CARDS NO CELULAR / TABELA NO DESKTOP)
// =============================================================================
void RenderizarJanelaProdutos(bool *p_open, int usuario_id, std::string tipoNegocio)
{
    extern sqlite3 *db;

    if (!p_open || !*p_open)
        return;

    std::string idModal = "Produtos e Serviços - " + tipoNegocio + "##ModalProdutosExclusivo";
    if (!ImGui::IsPopupOpen(idModal.c_str()))
    {
        ImGui::OpenPopup(idModal.c_str());
    }

    // --- 1. DETECÇÃO DE TELA (MOBILE VS DESKTOP) ---
    ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    bool isMobile = (displaySize.x < 680.0f);

    float modalW = isMobile ? (displaySize.x * 0.96f) : (std::min)(920.0f, displaySize.x * 0.92f);
    float modalH = isMobile ? (displaySize.y * 0.92f) : (std::min)(730.0f, displaySize.y * 0.90f);

    ImGui::SetNextWindowSize(ImVec2(modalW, modalH), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    ImDrawList *draw_list = ImGui::GetBackgroundDrawList();
    draw_list->AddRectFilled(ImVec2(0, 0), displaySize, IM_COL32(0, 0, 0, 175));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(isMobile ? 12.0f : 18.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);

    if (ImGui::BeginPopupModal(idModal.c_str(), p_open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize))
    {
        static char nomeProd[64] = "";
        static float custoProd = 0.0f;
        static float vendaProd = 0.0f;
        static int qtdProd = 0;

        static int tipoSelecionado = 0;
        const char *tiposItens[] = {"Produto", "Consumivel", "Servico"};

        static bool abrirFormCadastro = false;
        static bool mostrarAvisoEstoqueInsuficiente = false;

        // Estado do Popup de Ação Rápida ao tocar/clicar no item
        static int itemAcaoId = -1;
        static std::string itemAcaoNome = "";
        static std::string itemAcaoTipo = "";
        static double itemAcaoCusto = 0.0;
        static double itemAcaoVenda = 0.0;
        static int itemAcaoEstoque = 0;
        static int itemAcaoVendidos = 0;
        static double itemAcaoLucro = 0.0;
        static int qtdOperacao = 1;
        static int modoOperacaoModal = 0; // 0: Menu Escolha, 1: Vender, 2: Repor, 3: Confirmar Exclusão
        static bool abrirPopupAcaoItem = false;

        GarantirSchemaEstoqueRobusto(db);

        float availW = ImGui::GetContentRegionAvail().x;
        float btnH = isMobile ? 38.0f : 32.0f;
        float spacing = ImGui::GetStyle().ItemSpacing.x;

        // --- CÁLCULOS DE DESEMPENHO ---
        double lucroHistoricoTotalGeral = 0.0;
        double capitalEmEstoqueGeral = 0.0;
        if (db != nullptr)
        {
            const char *sqlLucro = "SELECT COALESCE(SUM(h.lucro_total), 0.0) "
                                   "FROM historico_vendas h "
                                   "INNER JOIN estoque_barbearia e ON h.item_id = e.id "
                                   "WHERE e.usuario_id = ?;";
            sqlite3_stmt *stmtLucro = nullptr;
            if (sqlite3_prepare_v2(db, sqlLucro, -1, &stmtLucro, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_int(stmtLucro, 1, usuario_id);
                if (sqlite3_step(stmtLucro) == SQLITE_ROW)
                    lucroHistoricoTotalGeral = sqlite3_column_double(stmtLucro, 0);
                sqlite3_finalize(stmtLucro);
            }

            const char *sqlCapital = "SELECT COALESCE(SUM(custo * estoque), 0.0) FROM estoque_barbearia WHERE usuario_id = ? AND estoque > 0 AND (ativo = 1 OR ativo IS NULL);";
            sqlite3_stmt *stmtCapital = nullptr;
            if (sqlite3_prepare_v2(db, sqlCapital, -1, &stmtCapital, nullptr) == SQLITE_OK)
            {
                sqlite3_bind_int(stmtCapital, 1, usuario_id);
                if (sqlite3_step(stmtCapital) == SQLITE_ROW)
                    capitalEmEstoqueGeral = sqlite3_column_double(stmtCapital, 0);
                sqlite3_finalize(stmtCapital);
            }
        }

        // =========================================================================
        // 1. CABEÇALHO RESPONSIVO
        // =========================================================================
        if (isMobile)
        {
            if (BotaoCancelar("← Voltar ao Painel", ImVec2(-FLT_MIN, btnH)))
            {
                *p_open = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "📦 ESTOQUE E SERVIÇOS");
        }
        else
        {
            if (BotaoCancelar("← Voltar / Fechar", ImVec2(160, btnH)))
            {
                *p_open = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            const char *tituloDesempenho = "📦 Visão Geral de Desempenho do Estoque";
            float largTituloDes = ImGui::CalcTextSize(tituloDesempenho).x;
            ImGui::SetCursorPosX((availW - largTituloDes) * 0.5f + 40.0f);
            ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "%s", tituloDesempenho);
        }

        ImGui::Spacing();

        // =========================================================================
        // 2. CARDS DE INDICADORES (KPIs)
        // =========================================================================
        float kpiW = (availW - spacing) * 0.5f;
        float kpiH = isMobile ? 54.0f : 50.0f;

        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.11f, 0.20f, 0.14f, 1.0f));
        ImGui::BeginChild("CardKpiLucro", ImVec2(kpiW, kpiH), true, ImGuiWindowFlags_NoScrollbar);
        {
            ImGui::TextDisabled(isMobile ? "Lucro Histórico:" : "Lucro Histórico Total:");
            ImGui::TextColored(ImVec4(0.25f, 1.0f, 0.45f, 1.0f), "R$ %.2f", lucroHistoricoTotalGeral);
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::SameLine();

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.20f, 0.18f, 0.10f, 1.0f));
        ImGui::BeginChild("CardKpiEstoque", ImVec2(kpiW, kpiH), true, ImGuiWindowFlags_NoScrollbar);
        {
            ImGui::TextDisabled(isMobile ? "Em Estoque:" : "Capital em Estoque:");
            ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.30f, 1.0f), "R$ %.2f", capitalEmEstoqueGeral);
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::PopStyleVar();
        ImGui::Spacing();

        // =========================================================================
        // 3. BOTÃO DE NOVO CADASTRO
        // =========================================================================
        float btnNovoW = isMobile ? -FLT_MIN : 230.0f;
        if (BotaoSucesso(abrirFormCadastro ? "✕ Fechar Formulário" : "+ Cadastrar Novo Item", ImVec2(btnNovoW, btnH)))
        {
            abrirFormCadastro = !abrirFormCadastro;
        }

        if (abrirFormCadastro)
        {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.15f, 0.18f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);

            float formH = isMobile ? 330.0f : 245.0f;
            if (ImGui::BeginChild("PainelCadastroItem", ImVec2(availW, formH), true))
            {
                ImGui::TextColored(ImVec4(0.4f, 0.85f, 1.0f, 1.0f), "✨ Novo Item / Cadastro Rápido");
                ImGui::Separator();
                ImGui::Spacing();

                if (isMobile)
                {
                    ImGui::Text("Nome do Item:");
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    ImGui::InputText("##inputNomeProd", nomeProd, IM_ARRAYSIZE(nomeProd));

                    ImGui::Text("Categoria / Tipo:");
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    ImGui::Combo("##comboTipoProd", &tipoSelecionado, tiposItens, IM_ARRAYSIZE(tiposItens));

                    ImGui::Text("Custo (R$) / Venda (R$):");
                    float halfW = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
                    ImGui::SetNextItemWidth(halfW);
                    ImGui::InputFloat("##inputCustoProd", &custoProd, 0.0f, 0.0f, "Custo: %.2f");
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(halfW);
                    ImGui::InputFloat("##inputVendaProd", &vendaProd, 0.0f, 0.0f, "Venda: %.2f");

                    if (tipoSelecionado != 2)
                    {
                        ImGui::Text("Estoque Inicial:");
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::InputInt("##inputQtdProd", &qtdProd);
                    }
                }
                else
                {
                    if (ImGui::BeginTable("TabelaCadastroItem", 2, ImGuiTableFlags_SizingFixedFit, ImVec2(0, 0)))
                    {
                        ImGui::TableSetupColumn("Rotulo", ImGuiTableColumnFlags_WidthFixed, 160.0f);
                        ImGui::TableSetupColumn("Campo", ImGuiTableColumnFlags_WidthStretch);

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::Text("Nome do Item:");
                        ImGui::TableSetColumnIndex(1);
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::InputText("##inputNomeProd", nomeProd, IM_ARRAYSIZE(nomeProd));

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::Text("Tipo / Categoria:");
                        ImGui::TableSetColumnIndex(1);
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::Combo("##comboTipoProd", &tipoSelecionado, tiposItens, IM_ARRAYSIZE(tiposItens));

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::Text("Preço de Custo (R$):");
                        ImGui::TableSetColumnIndex(1);
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::InputFloat("##inputCustoProd", &custoProd, 0.5f, 1.0f, "%.2f");

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::Text("Preço de Venda (R$):");
                        ImGui::TableSetColumnIndex(1);
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::InputFloat("##inputVendaProd", &vendaProd, 0.5f, 1.0f, "%.2f");

                        if (tipoSelecionado != 2)
                        {
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            ImGui::AlignTextToFramePadding();
                            ImGui::Text("Estoque Inicial:");
                            ImGui::TableSetColumnIndex(1);
                            ImGui::SetNextItemWidth(-FLT_MIN);
                            ImGui::InputInt("##inputQtdProd", &qtdProd);
                        }

                        ImGui::EndTable();
                    }
                }

                ImGui::Spacing();
                if (BotaoSucesso("✅ Salvar Item no Estoque##btnSalvarProd", ImVec2(-FLT_MIN, btnH)))
                {
                    if (strlen(nomeProd) > 0 && db != nullptr)
                    {
                        if (qtdProd < 0 || tipoSelecionado == 2)
                            qtdProd = 0;

                        const char *sql = "INSERT INTO estoque_barbearia (usuario_id, nome, tipo, custo, venda, estoque, ativo) VALUES (?, ?, ?, ?, ?, ?, 1);";
                        sqlite3_stmt *stmt = nullptr;
                        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK)
                        {
                            sqlite3_bind_int(stmt, 1, usuario_id);
                            sqlite3_bind_text(stmt, 2, nomeProd, -1, SQLITE_TRANSIENT);
                            sqlite3_bind_text(stmt, 3, tiposItens[tipoSelecionado], -1, SQLITE_STATIC);
                            sqlite3_bind_double(stmt, 4, (double)custoProd);
                            sqlite3_bind_double(stmt, 5, (double)vendaProd);
                            sqlite3_bind_int(stmt, 6, qtdProd);
                            sqlite3_step(stmt);
                            sqlite3_finalize(stmt);
                        }

                        memset(nomeProd, 0, sizeof(nomeProd));
                        custoProd = 0.0f;
                        vendaProd = 0.0f;
                        qtdProd = 0;
                        abrirFormCadastro = false;
                    }
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();

        // =========================================================================
        // 4. ABAS E INVENTÁRIO (CARDS SEM SCROLL HORIZONTAL NO CELULAR / TABELA NO PC)
        // =========================================================================
        if (ImGui::BeginTabBar("AbasNichoEstoque", ImGuiTabBarFlags_FittingPolicyScroll))
        {
            auto RenderizarInventarioPorTipo = [&](const char *filtroTipo)
            {
                float alturaRestante = ImGui::GetContentRegionAvail().y;
                if (alturaRestante < 180.0f)
                    alturaRestante = 180.0f;

                struct ItemInventarioRow
                {
                    int id;
                    std::string nome;
                    std::string tipo;
                    double custo;
                    double venda;
                    int estoque;
                    int totalVendido;
                    double lucroAcumulado;
                };
                std::vector<ItemInventarioRow> itensFiltrados;

                if (db != nullptr)
                {
                    const char *sqlSelect =
                        "SELECT e.id, e.nome, e.tipo, e.custo, e.venda, e.estoque, "
                        "COALESCE(SUM(h.quantidade), 0) as total_vendido, "
                        "COALESCE(SUM(h.lucro_total), 0.0) as lucro_total "
                        "FROM estoque_barbearia e "
                        "LEFT JOIN historico_vendas h ON e.id = h.item_id "
                        "WHERE e.usuario_id = ? AND (e.ativo = 1 OR e.ativo IS NULL) "
                        "GROUP BY e.id ORDER BY e.nome ASC;";

                    sqlite3_stmt *stmtSelect = nullptr;
                    if (sqlite3_prepare_v2(db, sqlSelect, -1, &stmtSelect, nullptr) == SQLITE_OK)
                    {
                        sqlite3_bind_int(stmtSelect, 1, usuario_id);
                        while (sqlite3_step(stmtSelect) == SQLITE_ROW)
                        {
                            ItemInventarioRow r;
                            r.id = sqlite3_column_int(stmtSelect, 0);
                            const unsigned char *nomeItem = sqlite3_column_text(stmtSelect, 1);
                            const unsigned char *tipoItem = sqlite3_column_text(stmtSelect, 2);
                            r.nome = nomeItem ? (const char *)nomeItem : "";
                            r.tipo = tipoItem ? (const char *)tipoItem : "Produto";
                            r.custo = sqlite3_column_double(stmtSelect, 3);
                            r.venda = sqlite3_column_double(stmtSelect, 4);
                            r.estoque = sqlite3_column_int(stmtSelect, 5);
                            r.totalVendido = sqlite3_column_int(stmtSelect, 6);
                            r.lucroAcumulado = sqlite3_column_double(stmtSelect, 7);

                            if (std::string(filtroTipo) == "Geral" || r.tipo == filtroTipo)
                                itensFiltrados.push_back(r);
                        }
                        sqlite3_finalize(stmtSelect);
                    }
                }

                auto AbrirMenuAcoesItem = [&](const ItemInventarioRow &item, int modoInicial)
                {
                    itemAcaoId = item.id;
                    itemAcaoNome = item.nome;
                    itemAcaoTipo = item.tipo;
                    itemAcaoCusto = item.custo;
                    itemAcaoVenda = item.venda;
                    itemAcaoEstoque = item.estoque;
                    itemAcaoVendidos = item.totalVendido;
                    itemAcaoLucro = item.lucroAcumulado;
                    qtdOperacao = 1;
                    modoOperacaoModal = modoInicial;
                    abrirPopupAcaoItem = true;
                };

                if (isMobile)
                {
                    ImGui::TextDisabled("💡 Toque 2x no item ou no botão Ações:");
                    float innerW = availW;
                    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);

                    for (const auto &item : itensFiltrados)
                    {
                        ImGui::PushID(item.id);
                        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.14f, 0.16f, 0.20f, 1.0f));

                        if (ImGui::BeginChild("CardItemEst", ImVec2(innerW, 58.0f), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
                        {
                            float cardW = ImGui::GetContentRegionAvail().x;
                            float btnAcaoW = 76.0f;

                            ImGui::BeginGroup();
                            {
                                ImGui::PushTextWrapPos(cardW - btnAcaoW - 8.0f);
                                ImGui::TextColored(ImVec4(0.95f, 0.96f, 0.98f, 1.0f), "%s", item.nome.c_str());
                                ImGui::PopTextWrapPos();

                                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.50f, 1.0f), "R$ %.2f", item.venda);
                                ImGui::SameLine(0, 10);

                                if (item.tipo == "Servico")
                                    ImGui::TextColored(ImVec4(0.45f, 0.80f, 1.0f, 1.0f), "• Serviço");
                                else if (item.estoque <= 0)
                                    ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.30f, 1.0f), "• ESGOTADO");
                                else if (item.estoque <= 3)
                                    ImGui::TextColored(ImVec4(1.0f, 0.80f, 0.25f, 1.0f), "• Est: %d (Baixo)", item.estoque);
                                else
                                    ImGui::TextDisabled("• Est: %d un.", item.estoque);
                            }
                            ImGui::EndGroup();

                            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
                                AbrirMenuAcoesItem(item, 0);

                            ImGui::SameLine(cardW - btnAcaoW);
                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.45f, 0.72f, 1.0f));
                            if (ImGui::Button("Ações ▾", ImVec2(btnAcaoW, 34.0f)))
                                AbrirMenuAcoesItem(item, 0);
                            ImGui::PopStyleColor();
                        }
                        ImGui::EndChild();

                        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
                            AbrirMenuAcoesItem(item, 0);

                        ImGui::PopStyleColor();
                        ImGui::PopID();
                        ImGui::Spacing();
                    }

                    ImGui::PopStyleVar();
                }
                else
                {
                    // --- MODO DESKTOP: TABELA COMPLETA ---
                    ImGuiTableFlags flagsTabela = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
                    if (ImGui::BeginTable(filtroTipo, 7, flagsTabela, ImVec2(availW, alturaRestante)))
                    {
                        ImGui::TableSetupScrollFreeze(0, 1);
                        ImGui::TableSetupColumn("Nome", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Custo", ImGuiTableColumnFlags_WidthFixed, 72.0f);
                        ImGui::TableSetupColumn("Venda", ImGuiTableColumnFlags_WidthFixed, 72.0f);
                        ImGui::TableSetupColumn("Estoque", ImGuiTableColumnFlags_WidthFixed, 95.0f);
                        ImGui::TableSetupColumn("Vendidos", ImGuiTableColumnFlags_WidthFixed, 75.0f);
                        ImGui::TableSetupColumn("Lucro", ImGuiTableColumnFlags_WidthFixed, 85.0f);
                        ImGui::TableSetupColumn("Ações", ImGuiTableColumnFlags_WidthFixed, 195.0f);
                        ImGui::TableHeadersRow();

                        for (const auto &item : itensFiltrados)
                        {
                            ImGui::TableNextRow();
                            ImGui::PushID(item.id);

                            ImGui::TableSetColumnIndex(0);
                            ImGui::TextUnformatted(item.nome.c_str());
                            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
                                AbrirMenuAcoesItem(item, 1);

                            ImGui::TableSetColumnIndex(1);
                            ImGui::Text("R$ %.2f", item.custo);

                            ImGui::TableSetColumnIndex(2);
                            ImGui::Text("R$ %.2f", item.venda);

                            ImGui::TableSetColumnIndex(3);
                            if (item.tipo == "Servico")
                                ImGui::TextDisabled("Serviço");
                            else if (item.estoque <= 0)
                                ImGui::TextColored(ImVec4(1.0f, 0.25f, 0.25f, 1.0f), "0 (ESGOTADO)");
                            else if (item.estoque <= 3)
                                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "%d (Baixo)", item.estoque);
                            else
                                ImGui::Text("%d un.", item.estoque);

                            ImGui::TableSetColumnIndex(4);
                            ImGui::Text("%d un.", item.totalVendido);

                            ImGui::TableSetColumnIndex(5);
                            ImGui::TextColored(ImVec4(0.25f, 1.0f, 0.45f, 1.0f), "R$ %.2f", item.lucroAcumulado);

                            ImGui::TableSetColumnIndex(6);
                            if (item.estoque <= 0 && item.tipo != "Servico")
                            {
                                ImGui::BeginDisabled();
                                BotaoSucesso("Vender##dis", ImVec2(56, 24));
                                ImGui::EndDisabled();
                            }
                            else
                            {
                                if (BotaoSucesso("Vender##act", ImVec2(56, 24)))
                                    AbrirMenuAcoesItem(item, 1);
                            }

                            ImGui::SameLine();
                            if (item.tipo == "Servico")
                            {
                                ImGui::BeginDisabled();
                                ImGui::Button("Repor##dis", ImVec2(52, 24));
                                ImGui::EndDisabled();
                            }
                            else
                            {
                                if (ImGui::Button("Repor##act", ImVec2(52, 24)))
                                    AbrirMenuAcoesItem(item, 2);
                            }

                            ImGui::SameLine();
                            if (BotaoCancelar("Excluir##del", ImVec2(58, 24)))
                                AbrirMenuAcoesItem(item, 3);

                            ImGui::PopID();
                        }
                        ImGui::EndTable();
                    }
                }
            };

            if (ImGui::BeginTabItem("Geral"))
            {
                RenderizarInventarioPorTipo("Geral");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Produtos"))
            {
                RenderizarInventarioPorTipo("Produto");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Consumíveis"))
            {
                RenderizarInventarioPorTipo("Consumivel");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Serviços"))
            {
                RenderizarInventarioPorTipo("Servico");
                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }

        // =========================================================================
        // 5. POPUP CENTRAL DE AÇÕES DO ITEM (VENDER / REPOR / EXCLUIR / DETALHES)
        // =========================================================================
        if (abrirPopupAcaoItem)
        {
            ImGui::OpenPopup("Gerenciar Item##ModalAcaoItem");
            abrirPopupAcaoItem = false;
        }

        float popupAcaoW = isMobile ? (displaySize.x * 0.90f) : 400.0f;
        ImGui::SetNextWindowSize(ImVec2(popupAcaoW, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

        if (ImGui::BeginPopupModal("Gerenciar Item##ModalAcaoItem", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
        {
            float pW = ImGui::GetContentRegionAvail().x;
            bool ehServico = (itemAcaoTipo == "Servico");

            ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "📦 %s", itemAcaoNome.c_str());
            ImGui::TextDisabled("Venda: R$ %.2f | Custo: R$ %.2f | Lucro Total: R$ %.2f", itemAcaoVenda, itemAcaoCusto, itemAcaoLucro);
            if (!ehServico)
                ImGui::Text("Estoque Atual: %d un. (Vendidos: %d)", itemAcaoEstoque, itemAcaoVendidos);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (modoOperacaoModal == 0)
            {
                bool semEstoque = (!ehServico && itemAcaoEstoque <= 0);
                if (semEstoque)
                    ImGui::BeginDisabled();
                if (BotaoSucesso("💰 Vender / Dar Baixa", ImVec2(-FLT_MIN, 42.0f)))
                {
                    qtdOperacao = 1;
                    modoOperacaoModal = 1;
                }
                if (semEstoque)
                    ImGui::EndDisabled();

                ImGui::Spacing();

                if (ehServico)
                    ImGui::BeginDisabled();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.48f, 0.75f, 1.0f));
                if (ImGui::Button("📥 Repor Estoque", ImVec2(-FLT_MIN, 42.0f)))
                {
                    qtdOperacao = 1;
                    modoOperacaoModal = 2;
                }
                ImGui::PopStyleColor();
                if (ehServico)
                    ImGui::EndDisabled();

                ImGui::Spacing();

                if (BotaoCancelar("🗑️ Excluir Item", ImVec2(-FLT_MIN, 40.0f)))
                {
                    modoOperacaoModal = 3;
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                if (ImGui::Button("Fechar", ImVec2(-FLT_MIN, 38.0f)))
                {
                    ImGui::CloseCurrentPopup();
                }
            }
            else if (modoOperacaoModal == 1)
            {
                ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.5f, 1.0f), "💰 Quantidade para Vender:");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputInt("##qtdOpVenda", &qtdOperacao);
                if (qtdOperacao < 1)
                    qtdOperacao = 1;

                ImGui::Text("Total da Venda: R$ %.2f", itemAcaoVenda * qtdOperacao);
                ImGui::Spacing();

                float halfBtn = (pW - spacing) * 0.5f;
                if (BotaoSucesso("✅ Confirmar Venda", ImVec2(halfBtn, 40.0f)))
                {
                    if (!ehServico && (qtdOperacao > itemAcaoEstoque || itemAcaoEstoque <= 0))
                    {
                        mostrarAvisoEstoqueInsuficiente = true;
                        ImGui::CloseCurrentPopup();
                    }
                    else if (db != nullptr)
                    {
                        double lucroTransacao = (itemAcaoVenda - itemAcaoCusto) * qtdOperacao;
                        double valorBrutoVenda = itemAcaoVenda * qtdOperacao;

                        if (!ehServico)
                        {
                            const char *sqlUpdate = "UPDATE estoque_barbearia SET estoque = MAX(0, estoque - ?) WHERE id = ? AND usuario_id = ?;";
                            sqlite3_stmt *stmtUpdate = nullptr;
                            if (sqlite3_prepare_v2(db, sqlUpdate, -1, &stmtUpdate, nullptr) == SQLITE_OK)
                            {
                                sqlite3_bind_int(stmtUpdate, 1, qtdOperacao);
                                sqlite3_bind_int(stmtUpdate, 2, itemAcaoId);
                                sqlite3_bind_int(stmtUpdate, 3, usuario_id);
                                sqlite3_step(stmtUpdate);
                                sqlite3_finalize(stmtUpdate);
                            }

                            const char *sqlHist = "INSERT INTO historico_vendas (item_id, quantidade, lucro_total, data_venda) VALUES (?, ?, ?, datetime('now', 'localtime'));";
                            sqlite3_stmt *stmtHist = nullptr;
                            if (sqlite3_prepare_v2(db, sqlHist, -1, &stmtHist, nullptr) == SQLITE_OK)
                            {
                                sqlite3_bind_int(stmtHist, 1, itemAcaoId);
                                sqlite3_bind_int(stmtHist, 2, qtdOperacao);
                                sqlite3_bind_double(stmtHist, 3, lucroTransacao);
                                sqlite3_step(stmtHist);
                                sqlite3_finalize(stmtHist);
                            }
                        }

                        std::string prefixoCat = ehServico ? "" : "[Produto] ";
                        std::string descVenda = prefixoCat + itemAcaoNome + " (" + std::to_string(qtdOperacao) + "x)";
                        const char *tipoGravacao = ehServico ? "Servico" : "Produto";

                        const char *sqlFat = "INSERT INTO faturamento_historico (usuario_id, barbeiro_id, cliente, servico, valor, data, tipo) "
                                             "VALUES (?, 0, 'Venda Balcao', ?, ?, datetime('now', 'localtime'), ?);";
                        sqlite3_stmt *stmtFat = nullptr;
                        if (sqlite3_prepare_v2(db, sqlFat, -1, &stmtFat, nullptr) == SQLITE_OK)
                        {
                            int idContaVenda = (ctx.usuarioLogadoId > 0) ? ctx.usuarioLogadoId : usuario_id;
                            sqlite3_bind_int(stmtFat, 1, idContaVenda);
                            sqlite3_bind_text(stmtFat, 2, descVenda.c_str(), -1, SQLITE_TRANSIENT);
                            sqlite3_bind_double(stmtFat, 3, valorBrutoVenda);
                            sqlite3_bind_text(stmtFat, 4, tipoGravacao, -1, SQLITE_STATIC);
                            sqlite3_step(stmtFat);
                            sqlite3_finalize(stmtFat);
                        }
                        ImGui::CloseCurrentPopup();
                    }
                }
                ImGui::SameLine();
                if (BotaoCancelar("Voltar", ImVec2(halfBtn, 40.0f)))
                {
                    if (isMobile)
                        modoOperacaoModal = 0;
                    else
                        ImGui::CloseCurrentPopup();
                }
            }
            else if (modoOperacaoModal == 2)
            {
                ImGui::TextColored(ImVec4(0.4f, 0.85f, 1.0f, 1.0f), "📥 Quantidade para Adicionar:");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputInt("##qtdOpRepor", &qtdOperacao);
                if (qtdOperacao < 1)
                    qtdOperacao = 1;

                ImGui::Spacing();
                float halfBtn = (pW - spacing) * 0.5f;
                if (BotaoSucesso("✅ Confirmar Reposição", ImVec2(halfBtn, 40.0f)))
                {
                    if (db != nullptr)
                    {
                        const char *sqlRepor = "UPDATE estoque_barbearia SET estoque = estoque + ? WHERE id = ? AND usuario_id = ?;";
                        sqlite3_stmt *stmtRepor = nullptr;
                        if (sqlite3_prepare_v2(db, sqlRepor, -1, &stmtRepor, nullptr) == SQLITE_OK)
                        {
                            sqlite3_bind_int(stmtRepor, 1, qtdOperacao);
                            sqlite3_bind_int(stmtRepor, 2, itemAcaoId);
                            sqlite3_bind_int(stmtRepor, 3, usuario_id);
                            sqlite3_step(stmtRepor);
                            sqlite3_finalize(stmtRepor);
                        }
                    }
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (BotaoCancelar("Voltar", ImVec2(halfBtn, 40.0f)))
                {
                    if (isMobile)
                        modoOperacaoModal = 0;
                    else
                        ImGui::CloseCurrentPopup();
                }
            }
            else if (modoOperacaoModal == 3)
            {
                ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "⚠️ Deseja realmente excluir este item?");
                ImGui::TextWrapped("O histórico financeiro já registrado será mantido.");
                ImGui::Spacing();

                float halfBtn = (pW - spacing) * 0.5f;
                if (BotaoCancelar("🗑️ Sim, Excluir", ImVec2(halfBtn, 40.0f)))
                {
                    if (db != nullptr)
                    {
                        const char *sqlSoft = "UPDATE estoque_barbearia SET ativo = 0 WHERE id = ? AND usuario_id = ?;";
                        sqlite3_stmt *stmtDel = nullptr;
                        if (sqlite3_prepare_v2(db, sqlSoft, -1, &stmtDel, nullptr) == SQLITE_OK)
                        {
                            sqlite3_bind_int(stmtDel, 1, itemAcaoId);
                            sqlite3_bind_int(stmtDel, 2, usuario_id);
                            sqlite3_step(stmtDel);
                            sqlite3_finalize(stmtDel);
                        }
                    }
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancelar", ImVec2(halfBtn, 40.0f)))
                {
                    if (isMobile)
                        modoOperacaoModal = 0;
                    else
                        ImGui::CloseCurrentPopup();
                }
            }

            ImGui::EndPopup();
        }

        // --- MODAL DE AVISO DE ESTOQUE INSUFICIENTE ---
        if (mostrarAvisoEstoqueInsuficiente)
        {
            ImGui::OpenPopup("Estoque Insuficiente##AvisoModal");
            mostrarAvisoEstoqueInsuficiente = false;
        }

        ImGui::SetNextWindowSize(ImVec2(isMobile ? (displaySize.x * 0.88f) : 380.0f, 0.0f), ImGuiCond_Always);
        if (ImGui::BeginPopupModal("Estoque Insuficiente##AvisoModal", NULL, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "⚠️ Operação Bloqueada!");
            ImGui::Spacing();
            ImGui::TextWrapped("Não foi possível realizar a venda pois o estoque está esgotado ou menor que a quantidade desejada.");
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (BotaoSucesso("Entendido (OK)", ImVec2(-FLT_MIN, 38)))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        ImGui::EndPopup();
    }
    else
    {
        *p_open = false;
    }

    ImGui::PopStyleVar(2);
}